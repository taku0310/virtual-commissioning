// 小型設備のシーンの動き。通信はせず、PLCの代わりに試験が指令を直接与える。
import assert from 'node:assert/strict'
import { afterEach, before, beforeEach, test } from 'node:test'
import { fileURLToPath } from 'node:url'

import { loadOip } from '../oip.mjs'
import { openSim } from '../sim.mjs'

const PROJECT = fileURLToPath(new URL('../../../machines/small-line/oip/', import.meta.url))
const HZ = 60
const [PRESENT, AT_STOPPER, UP, DOWN, DOOR] = ['%IX0.0', '%IX0.1', '%IX0.2', '%IX0.3', '%IX1.0']
const [RUN, LOWER, STOP] = ['%QX0.0', '%QX0.1', '%QX0.2']

let oip
let sim
before(async () => { oip = await loadOip(PROJECT) })
beforeEach(() => { sim = openSim(oip) })
afterEach(() => sim.dispose())

const run = (seconds, ...on) => {
  for (let i = 0; i < seconds * HZ; i++) sim.step(commands(on))
}
const commands = (on) => Object.fromEntries(['%QX0.0', '%QX0.1', '%QX0.2', '%QX1.0'].map((q) => [q, on.includes(q)]))
const sensorsOn = () => Object.entries(sim.sensors()).filter(([, on]) => on).map(([name]) => name).sort()

/** 条件が成り立つまで進めて、かかった秒数を返す。 */
function until(pred, limit, ...on) {
  for (let i = 0; i <= limit * HZ; i++) {
    if (pred()) return i / HZ
    sim.step(commands(on))
  }
  assert.fail(`${limit}秒以内に起きなかった: ${pred}`)
}
const conveyToStopper = () => {
  run(1)
  until(() => sim.sensors()[AT_STOPPER], 10, RUN, STOP)
}

test('止まっている間に、ワークが1個だけ置かれる', () => {
  run(1)
  assert.deepEqual(sensorsOn(), [PRESENT, UP, DOOR].sort())
  assert.deepEqual(sim.counts(), { spawned: 1, removed: 0 })
  run(30)
  assert.deepEqual(sensorsOn(), [PRESENT, UP, DOOR].sort())
  assert.deepEqual(sim.counts(), { spawned: 1, removed: 0 })
})

test('搬送すると、ストッパで止まる', () => {
  conveyToStopper()
  assert.deepEqual(sensorsOn(), [AT_STOPPER, UP, DOOR].sort())
  run(60, RUN, STOP)
  assert.deepEqual(sensorsOn(), [AT_STOPPER, UP, DOOR].sort())
  assert.deepEqual(sim.counts(), { spawned: 1, removed: 0 })
})

test('シリンダは片道1秒で、ワークに触れない', () => {
  conveyToStopper()
  run(1, STOP)
  const before = sim.workPositions()
  assert.equal(before.length, 1)
  until(() => !sim.sensors()[UP], 0.1, STOP, LOWER)
  const down = until(() => sim.sensors()[DOWN], 2, STOP, LOWER)
  assert.ok(down >= 0.85 && down <= 1.1, `下降 ${down} 秒`)
  run(1, STOP, LOWER)
  until(() => !sim.sensors()[DOWN], 0.1, STOP)
  const up = until(() => sim.sensors()[UP], 2, STOP)
  assert.ok(up >= 0.85 && up <= 1.1, `上昇 ${up} 秒`)
  for (const [axis, value] of before[0].entries()) {
    assert.ok(Math.abs(sim.workPositions()[0][axis] - value) < 0.001, `ワークが動いた: 軸 ${axis}`)
  }
})

test('ストッパを下げると、抜けて0.5秒以内に排出され、止めると次が置かれる', () => {
  conveyToStopper()
  run(1, STOP)
  until(() => !sim.sensors()[AT_STOPPER], 5, RUN)
  const t = until(() => sim.counts().removed === 1, 0.5, RUN)
  assert.ok(t > 0)
  run(0.5 - t, RUN)
  assert.equal(sim.counts().spawned, 1)
  until(() => sim.sensors()[PRESENT], 2)
  assert.deepEqual(sim.counts(), { spawned: 2, removed: 1 })
  run(0.5)
  assert.ok(sim.sensors()[PRESENT])
})

test('ドアは、指示したほうの向きにだけ動く', () => {
  run(1)
  sim.setDoor(true)
  run(1)
  assert.ok(sim.sensors()[DOOR])
  sim.setDoor(false)
  sim.setDoor(false)
  run(1)
  assert.equal(sim.sensors()[DOOR], false)
  assert.ok(!sim.doorClosed())
  sim.setDoor(true)
  run(1)
  assert.ok(sim.sensors()[DOOR])
  assert.ok(sim.doorClosed())
})

/** 安全ドアの部品だけを change で変えたシーン */
const withDoor = (change) => {
  const { scene } = oip.project
  return { ...oip, project: { ...oip.project, scene: { ...scene, parts: scene.parts.flatMap((p) => (p.id === 'door' ? change(p) : [p])) } } }
}

test('ドアの部品の名前と番地を変えても、開け閉めできる', () => {
  sim.dispose()
  sim = openSim(withDoor((p) => [{ ...p, id: 'gate-2', params: { ...p.params, tag: '%IX1.3' } }]))
  run(1)
  assert.ok(sim.doorClosed())
  sim.setDoor(false)
  run(1)
  assert.equal(sim.sensors()['%IX1.3'], false)
  assert.equal(sim.doorClosed(), false)
})

test('安全ドアがちょうど1つでなければ、理由を出して始めない', () => {
  assert.throws(() => openSim(withDoor(() => [])), /安全ドア.*0個/)
})

test('信号の変化と、投入と排出が、起きた順に残る', () => {
  conveyToStopper()
  run(1, STOP)
  until(() => sim.counts().removed === 1, 6, RUN)
  const names = sim.events.map((e) => `${e.name}${e.value ? '+' : '-'}`)
  const from = names.indexOf(`${PRESENT}+`)
  assert.ok(names.indexOf('spawned+') < from)
  assert.deepEqual(names.slice(from).filter((n) => n !== 'spawned+'),
    [`${PRESENT}+`, `${PRESENT}-`, `${AT_STOPPER}+`, `${AT_STOPPER}-`, 'removed+'])
})

test('指令のオブジェクトを使い回しても、書き換えた値で動く', () => {
  const shared = commands([])
  for (let i = 0; i < HZ; i++) sim.step(shared)
  Object.assign(shared, commands([RUN, STOP]))
  for (let i = 0; i < 5 * HZ && !sim.sensors()[AT_STOPPER]; i++) sim.step(shared)
  assert.ok(sim.sensors()[AT_STOPPER])
})
