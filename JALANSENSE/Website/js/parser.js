window.Parser = (() => {
  const RECORD_SIZE = 13;

  function parseArduino(buffer, fileName) {
    const dv = new DataView(buffer);
    const samples = [];
    const usable = Math.floor(buffer.byteLength / RECORD_SIZE) * RECORD_SIZE;

    for (let off = 0; off < usable; off += RECORD_SIZE) {
      const ms = dv.getUint32(off, true);
      const ax = dv.getInt16(off + 4, true) / 100;
      const ay = dv.getInt16(off + 6, true) / 100;
      const az = dv.getInt16(off + 8, true) / 100;
      const vib = dv.getUint16(off + 10, true) / 100;
      const status = dv.getUint8(off + 12);
      if (status > 2) continue;
      samples.push({ t: ms / 1000, ax, ay, az, vib, status });
    }

    if (!samples.length) {
      throw new Error("Struktur berkas biner tidak valid (membutuhkan frame 13-byte).");
    }
    const first = samples[0].t;
    samples.forEach(s => s.t -= first);
    return { fileName, format: "BIN (13-byte frame)", samples, labeled: true };
  }

  function parseBuffer(buffer, fileName = "JALAN01.BIN") {
    if (!buffer || buffer.byteLength < 13) {
      throw new Error("Berkas kosong atau korup.");
    }
    const lower = fileName.toLowerCase();
    if (lower.endsWith(".bin") && buffer.byteLength % 13 === 0) {
      return parseArduino(buffer, fileName);
    }
    if (lower.endsWith(".csv") || lower.endsWith(".txt")) {
      const text = new TextDecoder().decode(buffer);
      const lines = text.split(/\r?\n/).filter(x => x.trim());
      const samples = [];
      let start = 0;
      const head = lines[0].toLowerCase().split(/[,;\t]/).map(x => x.trim());
      if (head.some(x => Number.isNaN(Number(x)))) start = 1;

      for (let i = start; i < lines.length; i++) {
        const p = lines[i].split(/[,;\t]/).map(Number);
        if (p.length < 4 || !Number.isFinite(p[1])) continue;
        const t = Number.isFinite(p[0]) ? p[0] : (i - start) * 0.05;
        const ax = p[1], ay = p[2], az = p[3];
        const vib = Number.isFinite(p[4]) ? p[4] : Math.abs(Math.hypot(ax, ay, az) - 9.81);
        const status = Number.isFinite(p[5]) ? p[5] : (vib >= 4 ? 2 : vib >= 2 ? 1 : 0);
        samples.push({ t, ax, ay, az, vib, status });
      }
      if (!samples.length) throw new Error("Tidak ditemukan baris data sensor yang valid.");
      const t0 = samples[0].t;
      samples.forEach(s => s.t -= t0);
      return { fileName, format: "CSV", samples, labeled: true };
    }
    throw new Error("Ekstensi berkas tidak didukung. Gunakan .BIN atau .CSV.");
  }

  return { parseBuffer };
})();
