// ブラウザ版のOIPを、人と同じ操作で動かす試験。mac.sh が、全部を起動してから呼ぶ。
//   WEB_CYCLES  続けるサイクル数（既定 20）
//   WEB_HIDDEN_CYCLES  画面を隠したまま続けるサイクル数（既定 5）
//   WEB_SHOTS   画面の画像を置くフォルダ（無ければ残さない）
const assert = require('node:assert/strict')
const { spawn } = require('node:child_process')
const { mkdtempSync, rmSync } = require('node:fs')
const { networkInterfaces, tmpdir } = require('node:os')
const { join } = require('node:path')

const { chromium } = require('playwright')

const OIP_URL = 'http://127.0.0.1:8081/'
const PANEL_STATE = 'http://127.0.0.1:8080/api/state'
const CYCLES = Number(process.env.WEB_CYCLES ?? 20)
const HIDDEN_CYCLES = Number(process.env.WEB_HIDDEN_CYCLES ?? 5)
const SHOTS = process.env.WEB_SHOTS
const CYCLE_LIMIT_S = 12 // 1サイクルは約7秒
const POLL_MS = 50
const STAY_OFF_S = 4
const SETTLE_LIMIT_S = 40
const DOOR_LIMIT_S = 5
const RESET_TURNS = 3
const DEBUG_PORT = 9333
const NETWORK_QUIET_S = 5
// GPUのない機械でWebGPUを使うための指定
const GPU_ARGS = ['--enable-unsafe-webgpu', '--use-webgpu-adapter=swiftshader', '--enable-features=Vulkan', '--use-vulkan=swiftshader',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist']

const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const seconds = (since) => (performance.now() - since) / 1000

async function panel() {
  const { inputs, outputs, status } = await (await fetch(PANEL_STATE)).json()
  const on = (points) => points.filter((p) => p.name && p.value).map((p) => p.name)
  return { on: [...on(inputs), ...on(outputs)], outputs: on(outputs), connected: status.io_conn_count > 0 }
}

async function until(done, limitS, what) {
  const since = performance.now()
  while (!(await done())) {
    assert.ok(seconds(since) < limitS, `${limitS}秒以内に起きなかった: ${what}`)
    await sleep(POLL_MS)
  }
  return seconds(since)
}

const has = (name) => async () => (await panel()).on.includes(name)
const allOff = async () => (await panel()).outputs.length === 0

/** 続けて STAY_OFF_S 秒つながり、その間も出力がOFFのままであること。
 * GPUのない機械では、画面を開いた直後の描画でセンサー値の書き込みが途切れ、つなぎ直すことがある。
 * 切れている間のドアの開け閉めをPLCは数えないので、落ち着いてから操作する。 */
async function staysOff() {
  let since = performance.now()
  const limit = since + SETTLE_LIMIT_S * 1000
  while (seconds(since) < STAY_OFF_S) {
    const { connected, outputs } = await panel()
    assert.deepEqual(outputs, [], 'ドアを開け閉めしていないのに動き出した')
    if (!connected) since = performance.now()
    assert.ok(performance.now() < limit, `${SETTLE_LIMIT_S}秒たっても、PLCとの接続が落ち着かない`)
    await sleep(POLL_MS)
  }
}

/** PCのネットワークの構成が、NETWORK_QUIET_S 秒続けて変わらなくなるまで待つ。
 * コンテナの起動の直後は変わり続け、その間に開くと、Chromeが読み込みを ERR_NETWORK_CHANGED で打ち切る。 */
async function networkSettles() {
  const look = () => JSON.stringify(networkInterfaces())
  let before = look()
  let since = performance.now()
  await until(() => {
    const now = look()
    if (now !== before) since = performance.now()
    before = now
    return seconds(since) >= NETWORK_QUIET_S
  }, 40, 'ネットワークの構成が落ち着く')
}

const pageLog = [] // 画面のプログラムが出した警告と誤り。失敗したときに表示する
let shown = null // 今の画面

/** 失敗したときの画面の様子を、CIの記録に残す。 */
async function describePage() {
  console.error(`画面の記録（終わりの40件）:\n${pageLog.slice(-40).join('\n')}`)
  if (!shown || shown.isClosed()) return
  const look = shown.evaluate(() => ({
    hooks: Object.keys(window.__oip ?? {}),
    project: window.__oip?.store?.getState().projectName,
    gpu: !!navigator.gpu,
    text: document.body.innerText.slice(0, 1500),
  }))
  console.error('画面の状態:', await Promise.race([look, sleep(5000).then(() => '5秒たっても答えない')]).catch((e) => e.message))
}

async function openOip(context) {
  const page = await context.newPage()
  shown = page
  page.on('console', (m) => ['error', 'warning'].includes(m.type()) && pageLog.push(m.text().slice(0, 300)))
  page.on('crash', () => pageLog.push('画面が落ちた'))
  page.on('dialog', (d) => {
    console.error(`画面の警告: ${d.message()}`)
    process.exit(1)
  })
  page.on('pageerror', (e) => pageLog.push(`画面の誤り: ${e.message}`))
  await page.goto(OIP_URL, { waitUntil: 'domcontentloaded' })
  await page.waitForSelector('html[data-vc-ready]', { state: 'attached', timeout: 60_000 })
  return page
}

const button = (page, tutorial) => page.locator(`.run-button${tutorial}`)
const run = (page) => button(page, ':not(.pause):not(.stop)').first().click()
const shoot = async (page, name) => SHOTS && (await page.screenshot({ path: join(SHOTS, `${name}.png`) }))
const projectName = (page) => page.evaluate(() => window.__oip.store.getState().projectName ?? '')

async function setDoor(page, closed) {
  await page.getByText('安全ドア', { exact: true }).first().click()
  await page.keyboard.press('c')
  await until(async () => (await has('S_DOOR_CLOSED')()) === closed, DOOR_LIMIT_S, `ドアが${closed ? '閉まる' : '開く'}`)
}

/** 下降端が n 回ONになるまで待つ。 */
async function countCycles(n) {
  let count = 0
  let before = false
  const since = performance.now()
  while (count < n) {
    const now = await has('S_CYL_DOWN')()
    if (now && !before) count++
    before = now
    assert.ok(seconds(since) < n * CYCLE_LIMIT_S, `${n}サイクルのうち${count}で止まった`)
    await sleep(POLL_MS)
  }
  return seconds(since)
}

/** Chromeの仲間でないブラウザ（Safariなど）では、Chromeを案内し、隠れても続ける仕組みを使わないこと。 */
async function otherBrowser(browser) {
  const context = await browser.newContext()
  await context.addInitScript(() => delete Navigator.prototype.userAgentData) // Safariにはない
  const page = await context.newPage()
  const notice = page.waitForEvent('dialog', { timeout: 20_000 })
  const opened = page.goto(OIP_URL, { waitUntil: 'domcontentloaded' })
  const dialog = await notice
  assert.match(dialog.message(), /Chrome/)
  await dialog.accept()
  await opened
  assert.equal(await page.evaluate(() => Object.hasOwn(document, 'visibilityState')), false)
  await context.close()
}

/** 実行し、ドアを開け閉めするまで動かないことと、開け閉めで運転に戻ることを確かめる。
 * GPUのない機械では、画面を開いて数秒たってからも1秒ほど固まることがある。開け閉めと重なって接続が切れたら、
 * PLCは設計どおり数えないので、やり直す。切れていないのに動かなければ、不合格にする。 */
async function runAndReset(page, when) {
  await run(page)
  await until(async () => (await panel()).connected, 30, `${when}の接続`)
  for (let turn = 1; turn <= RESET_TURNS; turn++) {
    await staysOff()
    await setDoor(page, false)
    await setDoor(page, true)
    let lost = false
    await until(async () => {
      const { on, connected } = await panel()
      lost = !connected
      return lost || on.includes('Y_CONV_RUN')
    }, 10, `${when}の、ドアの開け閉めでの運転`)
    if (!lost) return
    console.log(`${when}: ドアの操作中に接続が切れたので、やり直す（${turn}回目）`)
  }
  assert.fail(`${when}: ドアを操作するたびに、接続が切れる`)
}

/** 画面が本当に隠れているか。隠れると、Chromeは描画の合図を出さない。 */
async function isDrawn(url) {
  const expression = `Promise.race([new Promise((r) => requestAnimationFrame(() => r(true))),
    new Promise((r) => setTimeout(r, 1500, false))])`
  const ws = new WebSocket(url)
  await new Promise((resolve, reject) => Object.assign(ws, { onopen: resolve, onerror: reject }))
  const answer = new Promise((resolve) => (ws.onmessage = ({ data }) => resolve(JSON.parse(data).result.result.value)))
  ws.send(JSON.stringify({ id: 1, method: 'Runtime.evaluate', params: { expression, awaitPromise: true, returnByValue: true } }))
  return answer.finally(() => ws.close())
}

/** OIPのタブを別のタブで隠しても、運転が続くこと。
 * Playwrightはつないでいる間、隠れたタブも見えているように扱う。Chromeを自分で起動し、隠す前にPlaywrightを切り離す。 */
async function hiddenTab() {
  const profile = mkdtempSync(join(tmpdir(), 'vc-chrome-'))
  // 隠れて5分たつと、タイマーは1分に1回になる。その5分を10秒に縮める。
  const args = ['--headless=new', '--no-sandbox', '--no-first-run', '--lang=ja', '--window-size=1400,950', `--user-data-dir=${profile}`,
    `--remote-debugging-port=${DEBUG_PORT}`, ...GPU_ARGS, '--enable-features=Vulkan,IntensiveWakeUpThrottling:grace_period_seconds/10']
  const chrome = spawn(chromium.executablePath(), [...args, 'about:blank'], { stdio: 'ignore', detached: true })
  const debug = (path, options) => fetch(`http://127.0.0.1:${DEBUG_PORT}${path}`, options)
  try {
    await until(() => debug('/json/version').then(() => true, () => false), 20, 'Chromeの起動')
    const browser = await chromium.connectOverCDP(`http://127.0.0.1:${DEBUG_PORT}`)
    await runAndReset(await openOip(browser.contexts()[0]), '隠す前')
    await browser.close() // 切り離すだけで、Chromeは動き続ける

    const oip = (await (await debug('/json')).json()).find((t) => t.type === 'page' && t.url.startsWith(OIP_URL))
    await debug('/json/new?about:blank', { method: 'PUT' })
    await until(async () => !(await isDrawn(oip.webSocketDebuggerUrl)), 10, 'OIPのタブが隠れる')
    console.log(`タブを隠して${HIDDEN_CYCLES}サイクル ${(await countCycles(HIDDEN_CYCLES)).toFixed(1)} 秒`)
  } finally {
    const gone = new Promise((r) => chrome.once('exit', r))
    process.kill(-chrome.pid, 'SIGKILL') // 子のプロセスも一緒に止める。残ると、フォルダに書き続ける
    await gone
    rmSync(profile, { recursive: true, force: true, maxRetries: 10, retryDelay: 200 })
  }
}

async function main() {
  await networkSettles()
  const browser = await chromium.launch({ channel: 'chromium', args: GPU_ARGS })
  const context = await browser.newContext({ viewport: { width: 1400, height: 850 }, locale: 'ja-JP' })
  await otherBrowser(browser)
  let page = await openOip(context)
  console.log(`開いた: ${await projectName(page)}`)
  await shoot(page, 'opened')
  const canvas = await page.locator('canvas').first().screenshot()
  assert.ok(canvas.length > 100_000, `3Dの画面に何も描かれていない（画像 ${canvas.length} バイト）`)

  await run(page)
  console.log(`搬送の開始まで ${(await until(has('Y_CONV_RUN'), 30, '搬送の開始')).toFixed(1)} 秒`)
  console.log(`${CYCLES}サイクル ${(await countCycles(CYCLES)).toFixed(1)} 秒`)
  await shoot(page, 'running')

  await setDoor(page, false)
  console.log(`ドア開から停止まで ${(await until(allOff, 2, 'ドア開での停止')).toFixed(2)} 秒`)
  await staysOff()
  await setDoor(page, true)
  await until(has('Y_LAMP_GREEN'), 5, 'ドアの開け閉めでの復帰')

  // 異常で止めてから、すぐに実行し直す（シーンは、ドアが閉まった始めの状態に戻る）
  await setDoor(page, false)
  await until(allOff, 2, 'ドア開での停止')
  await button(page, '.stop').click()
  await runAndReset(page, '実行し直したあと')

  await page.close()
  console.log(`画面を閉じてから停止まで ${(await until(allOff, 2, '画面を閉じたときの停止')).toFixed(2)} 秒`)

  page = await openOip(context)
  await runAndReset(page, '開き直したあと')
  await browser.close()

  await until(allOff, 2, '画面を閉じたときの停止')
  await hiddenTab()
  console.log('合格')
}

main().catch(async (e) => {
  console.error(e)
  await describePage()
  process.exit(1)
})
