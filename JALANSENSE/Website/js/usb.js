window.RailUSB = (() => {
  let port = null, reader = null, writer = null, queue = new Uint8Array(0), pending = [], reading = false;
  const decoder = new TextDecoder();

  function push(chunk) {
    const merged = new Uint8Array(queue.length + chunk.length);
    merged.set(queue);
    merged.set(chunk, queue.length);
    queue = merged;
    wake();
  }

  function wake() {
    while (pending.length) {
      const p = pending[0];
      if (p.kind === 'line') {
        const i = queue.indexOf(10);
        if (i < 0) break;
        const bytes = queue.slice(0, i);
        queue = queue.slice(i + 1);
        pending.shift();
        clearTimeout(p.timer);
        p.resolve(decoder.decode(bytes).replace(/\r$/, ''));
      } else {
        if (queue.length < p.size) break;
        const out = queue.slice(0, p.size);
        queue = queue.slice(p.size);
        pending.shift();
        clearTimeout(p.timer);
        p.resolve(out);
      }
    }
  }

  async function pump() {
    if (reading) return;
    reading = true;
    try {
      while (port && reader) {
        const { value, done } = await reader.read();
        if (done) break;
        if (value) push(value);
      }
    } catch (e) {
      pending.splice(0).forEach(p => { clearTimeout(p.timer); p.reject(e); });
    } finally {
      reading = false;
    }
  }

  function readLine(timeoutMs = 8000) {
    return new Promise((resolve, reject) => {
      const p = { kind: 'line', resolve, reject, timer: null };
      p.timer = setTimeout(() => {
        const i = pending.indexOf(p);
        if (i >= 0) pending.splice(i, 1);
        reject(new Error('Timeout membaca respons perangkat. Pastikan modul dalam posisi STOP.'));
      }, timeoutMs);
      pending.push(p);
      wake();
    });
  }

  function readExact(size, timeoutMs = 15000) {
    return new Promise((resolve, reject) => {
      const p = { kind: 'bytes', size, resolve, reject, timer: null };
      p.timer = setTimeout(() => {
        const i = pending.indexOf(p);
        if (i >= 0) pending.splice(i, 1);
        reject(new Error('Timeout saat mentransfer berkas dari MicroSD.'));
      }, timeoutMs);
      pending.push(p);
      wake();
    });
  }

  async function command(line) {
    if (!writer) throw new Error('Port serial belum terbuka.');
    await writer.write(new TextEncoder().encode('\n' + line + '\n'));
  }

  async function connect(baud) {
    if (!('serial' in navigator)) {
      throw new Error('Browser tidak mendukung Web Serial API.');
    }
    port = await navigator.serial.requestPort();
    try {
      await port.open({ baudRate: Number(baud), bufferSize: 4096 });
      reader = port.readable.getReader();
      writer = port.writable.getWriter();
      queue = new Uint8Array(0);
      pump();
      await new Promise(r => setTimeout(r, 2200));
    } catch (e) {
      try { await disconnect(); } catch {}
      throw e;
    }
  }

  async function listFiles() {
    if (!port) throw new Error('Perangkat belum terhubung.');
    await command('LIST');
    const files = [];
    const deadline = Date.now() + 10000;
    while (true) {
      const remaining = deadline - Date.now();
      if (remaining <= 0) throw new Error('Perangkat tidak merespons daftar berkas.');
      const line = await readLine(remaining);
      if (line === 'END_LIST') return files;
      if (line.startsWith('FILE:')) {
        const m = line.slice(5).match(/^(.*):(\d+)$/);
        if (m) files.push({ name: m[1], size: Number(m[2]) });
      } else if (line.startsWith('ERR:')) {
        throw new Error('Perangkat: ' + line.slice(4));
      }
    }
  }

  async function getMeta(fileName) {
    if (!port) return null;
    try {
      await command('META ' + fileName);
      let line = await readLine(2000);
      while (line && !line.startsWith('META:')) {
        line = await readLine(1500);
      }
      if (line.startsWith('META:')) {
        const parts = line.slice(5).split('|');
        return {
          roadName: (parts[0] || '').trim(),
          distanceM: Number(parts[1]) || 0
        };
      }
    } catch (e) {}
    return null;
  }

  async function readFileBuffer(name, onProgress = () => {}) {
    if (!port) throw new Error('Perangkat belum terhubung.');
    await command('GET ' + name);
    let line = await readLine(10000);
    while (line && !line.startsWith('SIZE:') && !line.startsWith('ERR:')) {
      line = await readLine(8000);
    }
    if (line.startsWith('ERR:')) {
      throw new Error(line.slice(4) === 'FILE_NOT_FOUND' ? 'Berkas tidak ditemukan di MicroSD.' : line);
    }
    const size = Number(line.slice(5));
    if (!Number.isSafeInteger(size) || size < 1 || size > 64 * 1024 * 1024) {
      throw new Error('Ukuran berkas tidak valid.');
    }
    const result = new Uint8Array(size);
    let offset = 0;
    while (offset < size) {
      const part = await readExact(Math.min(512, size - offset));
      result.set(part, offset);
      offset += part.length;
      onProgress(Math.floor((offset / size) * 100));
    }
    onProgress(100);
    return result.buffer;
  }

  async function disconnect() {
    try { if (reader) { await reader.cancel(); reader.releaseLock(); } } catch {}
    try { if (writer) { writer.releaseLock(); } } catch {}
    try { if (port) { await port.close(); } } catch {}
    port = reader = writer = null;
    queue = new Uint8Array(0);
    pending.splice(0).forEach(p => { clearTimeout(p.timer); p.reject(new Error('Koneksi USB terputus.')); });
  }

  return { connect, listFiles, getMeta, readFileBuffer, disconnect };
})();
