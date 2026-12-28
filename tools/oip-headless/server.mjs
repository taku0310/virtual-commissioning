// 画面なしのOIPを、試験からHTTPで操作できるようにする。
//   OIP_MODE    points = 144点を1点ずつ読み書きする（シーンなし）、scene = 設備のシーンを動かす
//   OIP_PROJECT scene のとき動かす、OIPのプロジェクトのフォルダ
//   OIP_TARGET  仮想リモートI/OのModbus（既定 192.168.250.1:502）
import { createServer } from 'node:http'

import { openLink } from './link.mjs'
import { loadOip } from './oip.mjs'
import { allPoints, inputPoints } from './points.mjs'
import { HZ, openSim } from './sim.mjs'

const HTTP_PORT = 8090
const LOOP_MS = 4
const [host, port] = (process.env.OIP_TARGET ?? '192.168.250.1:502').split(':')
const target = { host, port: Number(port) }

async function pointsMode() {
  const link = await openLink(await loadOip(), allPoints(), target)
  return {
    link,
    routes: {
      'GET /state': () => ({ mode: 'points', connected: link.connected(), commands: link.commands() }),
      'POST /inputs': (on) => {
        const names = inputPoints().map((p) => p.name)
        const unknown = Object.keys(on).filter((name) => !names.includes(name))
        if (unknown.length > 0) throw new Error(`入力の番地でない: ${unknown.join(', ')}`)
        link.write(Object.fromEntries(names.map((name) => [name, on[name] === true])))
        return {}
      },
    },
  }
}

/** 実時間に合わせてシーンを進め続ける。遅れたら、その分をまとめて進める。遅れの最大値（ms）を返す関数を返す。 */
function runRealtime(sim, link) {
  const start = performance.now()
  let steps = 0
  let maxLag = 0
  setInterval(() => {
    const elapsed = performance.now() - start
    maxLag = Math.max(maxLag, elapsed - (steps * 1000) / HZ)
    for (const due = Math.floor((elapsed * HZ) / 1000); steps < due; steps++) {
      sim.step(link.commands())
      link.write(sim.sensors())
    }
  }, LOOP_MS)
  return () => maxLag
}

async function sceneMode() {
  const oip = await loadOip(process.env.OIP_PROJECT)
  const sim = openSim(oip)
  // つなぐ前に1コマ進める。最初に全部0を書くと、PLCには、ドアが開いて閉まったように見える。
  sim.step({})
  const link = await openLink(oip, sim.tags, target, sim.sensors())
  const maxLag = runRealtime(sim, link)
  return {
    link,
    routes: {
      'GET /state': () => ({
        mode: 'scene',
        connected: link.connected(),
        commands: link.commands(),
        sensors: sim.sensors(),
        ...sim.counts(),
        door_closed: sim.doorClosed(),
        max_lag_ms: maxLag(),
      }),
      'GET /events': (_body, query) => ({ events: sim.events.slice(Number(query.get('from') ?? 0)) }),
      'POST /door': ({ closed }) => {
        if (typeof closed !== 'boolean') throw new Error('closed は true か false にする')
        sim.setDoor(closed)
        return {}
      },
    },
  }
}

const MODES = { points: pointsMode, scene: sceneMode }

async function readJson(request) {
  const chunks = []
  for await (const chunk of request) chunks.push(chunk)
  return chunks.length > 0 ? JSON.parse(Buffer.concat(chunks).toString('utf8')) : {}
}

const mode = MODES[process.env.OIP_MODE]
if (!mode) throw new Error(`OIP_MODE は ${Object.keys(MODES).join(' か ')} にする`)
const { link, routes } = await mode()

const server = createServer(async (request, response) => {
  const url = new URL(request.url, 'http://localhost')
  const route = routes[`${request.method} ${url.pathname}`]
  const reply = (status, body) => {
    response.writeHead(status, { 'content-type': 'application/json' })
    response.end(JSON.stringify(body))
  }
  if (!route) return reply(404, { error: 'not found' })
  try {
    reply(200, route(await readJson(request), url.searchParams))
  } catch (e) {
    reply(400, { error: e.message })
  }
})
server.listen(HTTP_PORT, () => console.log(`oip-headless: http :${HTTP_PORT}, modbus ${host}:${port}`))

process.once('SIGTERM', async () => {
  await link.close()
  process.exit(0)
})
