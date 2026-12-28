// 試験用のModbus TCPサーバー。FC4（読み）とFC16（書き）だけに答える。OIPのコードを使わない。
import { createServer } from 'node:net'

const HEADER_BYTES = 7
const READ_INPUT_REGISTERS = 4
const WRITE_REGISTERS = 16

/** outputs: FC4で返す語。writes: 届いた書き込み {first, words} の履歴 */
export async function startModbusServer(outputs) {
  const writes = []
  const sockets = new Set()
  const answer = (pdu) => {
    const [fc, first, count] = [pdu[0], pdu.readUInt16BE(1), pdu.readUInt16BE(3)]
    if (fc === READ_INPUT_REGISTERS) {
      const body = Buffer.alloc(2 + count * 2)
      body[0] = fc
      body[1] = count * 2
      for (let i = 0; i < count; i++) body.writeUInt16BE(outputs[first + i], 2 + i * 2)
      return body
    }
    if (fc !== WRITE_REGISTERS) return Buffer.from([fc | 0x80, 1])
    writes.push({ first, words: Array.from({ length: count }, (_, i) => pdu.readUInt16BE(6 + i * 2)) })
    return pdu.subarray(0, 5)
  }
  const server = createServer((socket) => {
    sockets.add(socket)
    let buffer = Buffer.alloc(0)
    socket.on('error', () => {})
    socket.on('close', () => sockets.delete(socket))
    socket.on('data', (chunk) => {
      buffer = Buffer.concat([buffer, chunk])
      while (buffer.length >= HEADER_BYTES && buffer.length >= 6 + buffer.readUInt16BE(4)) {
        const end = 6 + buffer.readUInt16BE(4)
        const pdu = answer(buffer.subarray(HEADER_BYTES, end))
        const header = Buffer.from(buffer.subarray(0, HEADER_BYTES))
        header.writeUInt16BE(pdu.length + 1, 4)
        socket.write(Buffer.concat([header, pdu]))
        buffer = buffer.subarray(end)
      }
    })
  })
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve))
  return {
    port: server.address().port,
    writes,
    close: () => new Promise((resolve) => {
      for (const s of sockets) s.destroy()
      server.close(resolve)
    }),
  }
}
