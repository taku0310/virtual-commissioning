// OIPのModbusクライアントを、NodeのTCPで動かす。通信が1秒途切れたら指令を全部OFFにするのも、OIPの動きのまま。
import { nodePlcIoHost } from '../../parts/oip/scripts/lib/plc-io-host.mjs'

/** initial は、つながって最初に書くセンサー値。なければ全部OFFを書く。 */
export async function openLink(oip, tags, { host, port }, initial = {}) {
  const { io, problems } = oip.modbusClientFromTags({ host, port }, tags)
  if (problems.length > 0) throw new Error(`番地の誤り: ${JSON.stringify(problems)}`)
  const session = new oip.ExternalPlcClientSession(nodePlcIoHost(), io, [], () => {})
  const commands = Object.fromEntries(session.driven.map((name) => [name, false]))
  await session.start(initial)
  return {
    driven: session.driven,
    write: (values) => Object.assign(commands, session.exchange(values)),
    commands: () => Object.assign(commands, session.exchange(null)),
    connected: () => {
      const { state, stale } = session.status()
      return state === 'polling' && !stale
    },
    close: () => session.stop(),
  }
}
