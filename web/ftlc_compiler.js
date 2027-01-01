/*
 * SPDX-License-Identifier: MIT
 *
 * FTLC itself in a page: ftlc.wasm is the compiler, compiled by itself to WebAssembly, see examples/CMakeLists.txt. It runs in
 * a worker, so that pictures go on meanwhile, and what it makes runs in the page.
 *
 * Module.ftlc has for a program: load() fetches it, which is 9 MB as a server sends it, and progress says how far that is, up to 1.
 * start(slot, source) compiles C that has a function float* flow(int n, float t), and state() says 1 while it is at it, 0 when it is done
 * and -1 if that failed. Then ms, bytes and error tell of it, and flow(slot, to, n, t) calls that function and copies 2 n floats to the program.
 */
(() => {
  const M = globalThis.Module ??= {}, source = document.currentScript.src.replace(/[^/]*$/, '');
  // What is in the worker: files in its memory, and as much of WASI as a compiler asks for.
  const work = () => {
    let compiler, last = 1;  // the number of a file, by which two are told apart
    const files = new Map(), OK = 0, BADF = 8, EXIST = 20, INVAL = 28, NOENT = 44, NOSYS = 52, decoder = new TextDecoder(), encoder = new TextEncoder();
    class Exit extends Error { constructor(code) { super('exit'); this.code = code; } }
    const run = async args => {
      let memory, said = '', wasm;
      const open = new Map([[0, {}], [1, { says: true }], [2, { says: true }], [3, { dir: true }]]);
      const view = () => new DataView(wasm.memory.buffer), bytes = () => new Uint8Array(wasm.memory.buffer);
      const list = s => (at, to) => { const v = view(); for (const a of s) { const b = encoder.encode(a + '\0'); v.setUint32(at, to, true); bytes().set(b, to); at += 4; to += b.length; } return OK; };
      const sizes = s => (n, all) => { view().setUint32(n, s.length, true); view().setUint32(all, s.reduce((k, a) => k + encoder.encode(a).length + 1, 0), true); return OK; };
      const name = (at, n) => decoder.decode(bytes().slice(at, at + n)).split('/').filter(p => p && p !== '.').join('/');
      const grow = (f, n) => { if (f.data.length < n) { const d = new Uint8Array(Math.max(n, 2 * f.data.length)); d.set(f.data.subarray(0, f.size)); f.data = d; } f.size = Math.max(f.size, n); };
      const write = (fd, iov, n, got, where) => {
        const o = open.get(fd), v = view();
        if (!o) return BADF;
        let all = 0, at = where ?? (o.append ? o.file?.size : o.at) ?? 0;
        for (let i = 0; i < n; i++, iov += 8) {
          const from = bytes().subarray(v.getUint32(iov, true), v.getUint32(iov, true) + v.getUint32(iov + 4, true));
          if (o.says) said += decoder.decode(from.slice()); else if (o.file) { grow(o.file, at + from.length); o.file.data.set(from, at); } else return BADF;
          at += from.length; all += from.length;
        }
        if (where === undefined) o.at = at;
        v.setUint32(got, all, true);
        return OK;
      };
      const read = (fd, iov, n, got, where) => {
        const o = open.get(fd), v = view();
        if (!o) return BADF;
        let all = 0, at = where ?? o.at ?? 0;
        for (let i = 0; i < n && o.file; i++, iov += 8) { const part = o.file.data.subarray(at, Math.min(o.file.size, at + v.getUint32(iov + 4, true))); bytes().set(part, v.getUint32(iov, true)); at += part.length; all += part.length; }
        if (where === undefined) o.at = at;
        v.setUint32(got, all, true);
        return OK;
      };
      const stat = (o, at) => { const v = view(); bytes().fill(0, at, at + 64); v.setBigUint64(at + 8, BigInt(o.file ? o.file.number ??= ++last : 1), true); v.setUint8(at + 16, o.dir ? 3 : o.file ? 4 : 2); v.setBigUint64(at + 24, 1n, true); v.setBigUint64(at + 32, BigInt(o.file?.size ?? 0), true); return OK; };
      const env = ['HOME=/', 'FTLC_NOCACHE=1'];
      const wasi = {
        args_get: list(args), args_sizes_get: sizes(args), environ_get: list(env), environ_sizes_get: sizes(env),
        clock_time_get: (c, _, at) => { view().setBigUint64(at, BigInt(Math.round((c ? performance.now() : performance.timeOrigin + performance.now()) * 1e6)), true); return OK; },
        clock_res_get: (_, at) => { view().setBigUint64(at, 1000n, true); return OK; },
        random_get: (at, n) => { for (let i = 0; i < n; i += 65536) crypto.getRandomValues(bytes().subarray(at + i, at + Math.min(n, i + 65536))); return OK; },
        proc_exit: code => { throw new Exit(code); }, sched_yield: () => OK, fd_sync: () => OK, fd_datasync: () => OK, fd_fdstat_set_flags: () => OK, fd_filestat_set_times: () => OK, path_filestat_set_times: () => OK,
        fd_prestat_get: (fd, at) => { if (fd !== 3) return BADF; view().setUint32(at, 0, true); view().setUint32(at + 4, 1, true); return OK; },
        fd_prestat_dir_name: (fd, at) => { bytes()[at] = 47; return OK; },
        fd_fdstat_get: (fd, at) => { const o = open.get(fd); if (!o) return BADF; bytes().fill(0, at, at + 24); view().setUint8(at, o.dir ? 3 : o.file ? 4 : 2); view().setBigUint64(at + 8, ~0n, true); view().setBigUint64(at + 16, ~0n, true); return OK; },
        fd_filestat_get: (fd, at) => { const o = open.get(fd); return o ? stat(o, at) : BADF; },
        fd_filestat_set_size: (fd, n) => { const f = open.get(fd)?.file; if (!f) return BADF; grow(f, Number(n)); f.size = Number(n); return OK; },
        fd_close: fd => open.delete(fd) ? OK : BADF,
        fd_read: (fd, iov, n, got) => read(fd, iov, n, got), fd_pread: (fd, iov, n, at, got) => read(fd, iov, n, got, Number(at)),
        fd_write: (fd, iov, n, got) => write(fd, iov, n, got), fd_pwrite: (fd, iov, n, at, got) => write(fd, iov, n, got, Number(at)),
        fd_seek: (fd, by, whence, to) => { const o = open.get(fd); if (!o?.file) return BADF; const at = Number(by) + [0, o.at ?? 0, o.file.size][whence]; if (at < 0) return INVAL; o.at = at; view().setBigUint64(to, BigInt(at), true); return OK; },
        fd_tell: (fd, to) => wasi.fd_seek(fd, 0n, 1, to),
        fd_readdir: (fd, at, n, cookie, got) => { view().setUint32(got, 0, true); return OK; },
        path_open: (dir, _, at, n, how, r0, r1, flags, to) => {
          const path = name(at, n);
          let file = files.get(path), fd = 4;
          if (!path) { while (open.has(fd)) fd++; open.set(fd, { dir: true }); view().setUint32(to, fd, true); return OK; }
          if (file && how & 1 && how & 4) return EXIST;
          if (!file && !(how & 1)) return NOENT;
          if (!file) files.set(path, file = { data: new Uint8Array(4096), size: 0 });
          if (how & 8) file.size = 0;
          while (open.has(fd)) fd++;
          open.set(fd, { file, at: 0, append: !!(flags & 1) });
          view().setUint32(to, fd, true);
          return OK;
        },
        path_filestat_get: (dir, _, at, n, to) => { const path = name(at, n); return !path ? stat({ dir: true }, to) : files.has(path) ? stat({ file: files.get(path) }, to) : NOENT; },
        path_unlink_file: (dir, at, n) => files.delete(name(at, n)) ? OK : NOENT, path_create_directory: () => OK, path_remove_directory: () => OK, path_readlink: () => INVAL,
        path_rename: (d0, at, n, d1, to, m) => { const f = files.get(name(at, n)); if (!f) return NOENT; files.delete(name(at, n)); files.set(name(to, m), f); return OK; },
      };
      const imports = {};
      for (const { module, name: what } of WebAssembly.Module.imports(compiler)) (imports[module] ??= {})[what] = wasi[what] ?? (() => NOSYS);
      wasm = (await WebAssembly.instantiate(compiler, imports)).exports;
      try { wasm._start(); return { code: 0, said }; } catch (e) { if (e instanceof Exit) return { code: e.code, said }; return { code: 99, said: said + e }; }
    };
    onmessage = async ({ data }) => {
      if (data.compiler) { compiler = data.compiler; return; }
      files.set('flow.c', { data: encoder.encode(data.source), size: encoder.encode(data.source).length });
      const begin = performance.now(), { code, said } = await run(['ftlc', '-O1', '-w', '-mexec-model=reactor', '/flow.c', '-o', '/flow.wasm']), f = files.get('flow.wasm');
      postMessage({ ms: performance.now() - begin, error: code ? said : '', made: code || !f ? null : f.data.slice(0, f.size) });
    };
  };
  let worker = null, loading = null, busy = false, failed = false;
  const made = [];
  const self = M.ftlc = {
    progress: 0, ms: 0, bytes: 0, error: '',
    load: () => loading ??= (async () => {
      const r = await fetch(source + 'ftlc.wasm');
      if (!r.ok) throw new Error('ftlc.wasm: ' + r.status);
      // How large it is when it is unpacked is known here only: a server tells how large it sends it.
      const reader = r.body.getReader(), parts = [];
      let got = 0;
      for (;;) { const { done, value } = await reader.read(); if (done) break; parts.push(value); got += value.length; self.progress = Math.min(0.95, got / 27e6); }
      const compiler = await WebAssembly.compile(await new Blob(parts).arrayBuffer());
      worker = new Worker(URL.createObjectURL(new Blob([`(${work})()`], { type: 'text/javascript' })));
      worker.postMessage({ compiler });
      self.progress = 1;
    })().catch(e => { console.warn(String(e)); self.progress = -1; }),
    start: (slot, text) => {
      busy = true; failed = false;
      worker.onmessage = async ({ data }) => {
        self.ms = data.ms; self.error = data.error;
        try {
          if (!data.made) throw new Error(data.error);
          self.bytes = data.made.length;
          const module = await WebAssembly.compile(data.made), imports = {};
          for (const { module: from, name } of WebAssembly.Module.imports(module)) (imports[from] ??= {})[name] = () => 52;
          made[slot] = (await WebAssembly.instantiate(module, imports)).exports;
          made[slot]._initialize?.();
        } catch (e) { console.warn(String(e)); failed = true; }
        busy = false;
      };
      worker.postMessage({ source: text });
    },
    state: () => busy ? 1 : failed ? -1 : 0,
    flow: (slot, to, n, t) => {
      const e = made[slot], at = Number(e.flow(n, t));
      new Float32Array(M.memory().buffer, to, 2 * n).set(new Float32Array(e.memory.buffer, at, 2 * n));
      return 0;
    },
  };
})();
