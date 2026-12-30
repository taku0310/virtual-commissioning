// 画面が隠れている間、page.js に合図を送り続ける。ワーカーのタイマーは、隠れても遅らされない。
// 受け取る値: 合図の間隔（ミリ秒）。0で止める。
let timer
onmessage = ({ data }) => {
  clearInterval(timer)
  if (data) timer = setInterval(() => postMessage(0), data)
}
