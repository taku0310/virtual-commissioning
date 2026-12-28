// OIPのプロジェクトを、画面も通信もなしで1コマずつ進める。
export const HZ = 60
const DOOR_ID = 'door'
const DOOR_CLOSED = '%IX1.0'
const SPAWNED = 'VC_SPAWNED'
const REMOVED = 'VC_REMOVED'

/** oip は loadOip(プロジェクト) の結果。 */
export function openSim(oip) {
  const { scene } = oip.project
  const wiring = oip.checkWiring(scene.parts)
  const broken = wiring.problems.filter((p) => p.severity === 'error')
  if (broken.length > 0) throw new Error(`シーンの配線の誤り: ${broken.map((p) => p.message).join('\n')}`)
  const tags = wiring.tags.filter((t) => t.name.startsWith('%')).map(({ name, type }) => ({ name, type }))
  const inputs = tags.filter((t) => t.name.startsWith('%I')).map((t) => t.name)

  const world = new oip.SimWorld(oip.contacts, scene, { hz: HZ })
  world.setBehaviorDrivenTags(tags.filter((t) => t.name.startsWith('%Q')).map((t) => t.name))
  const sensors = Object.fromEntries(inputs.map((name) => [name, false]))
  const counts = { spawned: 0, removed: 0 }
  const events = []
  let steps = 0
  let doorWanted = true
  let frame

  const recordCount = (name, now) => {
    for (; counts[name] < now; counts[name]++) events.push({ step: steps, name, value: true })
  }
  const read = () => {
    frame = world.frame()
    const now = Object.assign({}, ...Object.values(frame.tags ?? {}))
    recordCount('spawned', now[SPAWNED] ?? 0)
    for (const name of inputs) {
      const value = now[name] === true
      if (value !== sensors[name]) events.push({ step: steps, name, value })
      sensors[name] = value
    }
    recordCount('removed', now[REMOVED] ?? 0)
  }
  read()

  return {
    tags,
    events,
    step(commands) {
      // OIPは、前と同じオブジェクトなら中身を見ずに「変化なし」とするので、写しを渡す。
      world.setBehaviorInputTags({ ...commands })
      world.step()
      steps++
      read()
    },
    sensors: () => ({ ...sensors }),
    counts: () => ({ ...counts }),
    /** ドアを開けるか閉める。すでに同じ指示なら何もしない。シーンは閉まった状態で始まる。 */
    setDoor(closed) {
      if (closed !== doorWanted) world.usePart(DOOR_ID)
      doorWanted = closed
    },
    doorClosed: () => sensors[DOOR_CLOSED],
    /** ワークの中心 [x, y, z] の一覧 */
    workPositions: () => Array.from({ length: frame.positions.length / 3 }, (_, i) => [...frame.positions.slice(i * 3, i * 3 + 3)]),
    dispose: () => world.dispose(),
  }
}
