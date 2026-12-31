// Adds files to a release package in the browser: a .zip (Windows) keeps its entries as they are and gets the new ones
// after them; a .tar.gz (Linux) is opened, added to and compressed again, which keeps the program's right to run.
const utf8 = new TextEncoder(), text = new TextDecoder();

async function through(bytes, stream) {
  return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(stream)).arrayBuffer());
}

const CRC = Uint32Array.from({ length: 256 }, (_, n) => {
  for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1;
  return n >>> 0;
});
function crc32(b) {
  let c = 0xffffffff;
  for (let i = 0; i < b.length; i++) c = CRC[(c ^ b[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

function join(parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) { out.set(p, at); at += p.length; }
  return out;
}

// The package's one top folder, from its first entry's name.
const top = (name) => name.split("/")[0] + "/";

// files: [{ name, data }], the names inside the package's top folder.
export async function addToZip(zip, files, now = new Date()) {
  const v = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
  let end = zip.length - 22;
  while (end >= 0 && v.getUint32(end, true) !== 0x06054b50) end--;
  if (end < 0) throw new Error("the package is not a zip");
  const count = v.getUint16(end + 10, true), dirSize = v.getUint32(end + 12, true), dirAt = v.getUint32(end + 16, true);
  const root = top(text.decode(zip.subarray(dirAt + 46, dirAt + 46 + v.getUint16(dirAt + 28, true))));
  const time = now.getHours() << 11 | now.getMinutes() << 5 | now.getSeconds() >> 1;
  const date = now.getFullYear() - 1980 << 9 | now.getMonth() + 1 << 5 | now.getDate();
  const body = [zip.subarray(0, dirAt)], dir = [zip.subarray(dirAt, dirAt + dirSize)];
  let at = dirAt;
  for (const f of files) {
    const name = utf8.encode(root + f.name), data = await through(f.data, new CompressionStream("deflate-raw"));
    const fields = new Uint8Array(26), w = new DataView(fields.buffer); // the part both headers share
    w.setUint16(0, 20, true); w.setUint16(4, 8, true); // needs 2.0; deflate
    w.setUint16(6, time, true); w.setUint16(8, date, true);
    w.setUint32(10, crc32(f.data), true); w.setUint32(14, data.length, true); w.setUint32(18, f.data.length, true);
    w.setUint16(22, name.length, true);
    const where = new Uint8Array(14); // comment, disk, attributes: none; the entry's place
    new DataView(where.buffer).setUint32(10, at, true);
    body.push(Uint8Array.of(0x50, 0x4b, 3, 4), fields, name, data);
    dir.push(Uint8Array.of(0x50, 0x4b, 1, 2, 20, 0), fields, where, name);
    at += 30 + name.length + data.length;
  }
  const tail = new Uint8Array(22), t = new DataView(tail.buffer);
  t.setUint32(0, 0x06054b50, true);
  t.setUint16(8, count + files.length, true); t.setUint16(10, count + files.length, true);
  t.setUint32(12, dir.reduce((n, p) => n + p.length, 0), true); t.setUint32(16, at, true);
  return join([...body, ...dir, tail]);
}

export async function addToTarGz(gz, files, now = new Date()) {
  const tar = await through(gz, new DecompressionStream("gzip"));
  if (text.decode(tar.subarray(257, 262)) !== "ustar") throw new Error("the package is not a tar");
  const cstr = (b) => text.decode(b.subarray(0, b.includes(0) ? b.indexOf(0) : b.length));
  let end = 0, root = "";
  while (end < tar.length && tar[end]) { // up to the empty blocks that close it
    if (!root && "05".includes(String.fromCharCode(tar[end + 156]))) // a file or a folder, not a header about the next
      root = top(cstr(tar.subarray(end, end + 100)));
    end += 512 + Math.ceil(parseInt(cstr(tar.subarray(end + 124, end + 136)), 8) / 512) * 512;
  }
  const parts = [tar.subarray(0, end)];
  for (const f of files) {
    const h = new Uint8Array(512), put = (s, at) => h.set(utf8.encode(s), at);
    const octal = (n, digits, at) => put(n.toString(8).padStart(digits, "0"), at);
    put(root + f.name, 0); octal(0o644, 7, 100); octal(0, 7, 108); octal(0, 7, 116);
    octal(f.data.length, 11, 124); octal(Math.floor(now / 1000), 11, 136);
    put(" ".repeat(8), 148); put("0", 156); put("ustar\x0000", 257);
    octal(h.reduce((n, x) => n + x, 0), 6, 148); h[154] = 0;
    parts.push(h, f.data, new Uint8Array(-f.data.length & 511));
  }
  parts.push(new Uint8Array(1024));
  return through(join(parts), new CompressionStream("gzip"));
}
