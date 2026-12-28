// server.mjs を実際に起動して、仮想リモートI/Oに最初に届く値を見る。
import assert from 'node:assert/strict'
import { spawn } from 'node:child_process'
import { once } from 'node:events'
import { test } from 'node:test'
import { fileURLToPath } from 'node:url'

import { startModbusServer } from './modbus-server.mjs'

const at = (path) => fileURLToPath(new URL(path, import.meta.url))
const CYL_UP_AND_DOOR_CLOSED = 0x0104

test('最初の書き込みから、シーンのセンサー値になっている', { timeout: 30_000 }, async () => {
  const modbus = await startModbusServer([0, 0, 0, 0])
  const child = spawn(process.execPath, [at('../server.mjs')], {
    env: {
      ...process.env,
      OIP_MODE: 'scene',
      OIP_PROJECT: at('../../../machines/small-line/oip/'),
      OIP_TARGET: `127.0.0.1:${modbus.port}`,
    },
    stdio: 'ignore',
  })
  try {
    while (modbus.writes.length === 0) {
      assert.equal(child.exitCode, null, 'server.mjs が終わった')
      await new Promise((r) => setTimeout(r, 5))
    }
    // 全部0から始まると、PLCには、ドアが開いて閉まったように見える。
    assert.equal(modbus.writes[0].words[0], CYL_UP_AND_DOOR_CLOSED)
  } finally {
    child.kill()
    if (child.exitCode === null) await once(child, 'exit')
    await modbus.close()
  }
})
