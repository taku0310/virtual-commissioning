// parts/oip のコードを、画面なしで読み込む。TypeScriptなので、OIPの道具と同じくviteを通す。
import { dirname, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

import { declareBuiltIns } from '../../parts/oip/scripts/lib/builtIns.mjs'
import { lockDownForParts } from '../../parts/oip/scripts/lib/cliLockdown.mjs'
import { createServer } from '../../parts/oip/scripts/lib/cliVite.mjs'
import { loadProject } from '../../parts/oip/scripts/lib/projectLibrary.mjs'

const OIP_ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..', '..', 'parts', 'oip')
const MODULES = [
  '/src/core/io/externalIo.ts',
  '/src/editor/links/externalPlc.ts',
  '/src/plc/wiring.ts',
  '/src/sim/world.ts',
]

/** OIPのモジュールと、projectDir があればそのプロジェクトを返す。1つのプロセスで1回だけ呼べる。 */
export async function loadOip(projectDir) {
  const vite = await createServer({ root: OIP_ROOT, logLevel: 'error' })
  try {
    await lockDownForParts(vite)
    const oip = {}
    for (const path of MODULES) Object.assign(oip, await vite.ssrLoadModule(path))
    if (!projectDir) return oip
    const { failures } = await declareBuiltIns(vite)
    if (failures.length > 0) throw new Error(`標準の部品を読み込めない: ${JSON.stringify(failures)}`)
    const { errors, project } = await loadProject(vite, projectDir)
    if (errors) throw new Error(`プロジェクトを読み込めない: ${errors.join('\n')}`)
    oip.contacts = await (await vite.ssrLoadModule('/src/sim/contactModule.ts')).default()
    return { ...oip, project }
  } finally {
    await vite.close()
  }
}
