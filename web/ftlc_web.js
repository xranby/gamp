/*
 * SPDX-License-Identifier: MIT
 *
 * The page's half of ftlc_web.cpp: runs a WebAssembly module by ftlc with files, WebGL, keys, mouse, touch and sound.
 * cmake/ftlc_web_page.cmake writes this as NAME.js, with FTLC_FILES before it: which files the program finds, and where they are.
 * As Emscripten's it takes a global `Module` with canvas, arguments, noInitialRun, print, printErr, onRuntimeInitialized and
 * onAbort, and gives callMain(arguments).
 */
(() => {
  const M = globalThis.Module ??= {}, source = document.currentScript.src.replace(/\.js(\?.*)?$/, '');
  const canvas = M.canvas ?? document.getElementById('canvas'), print = M.print ?? console.log, printErr = M.printErr ?? console.warn;
  const files = new Map(), decoder = new TextDecoder(), encoder = new TextEncoder();
  let wasm, module, u8, u32, i32, f32, view, args = [];

  // The memory grows, and then has other arrays.
  const fresh = () => {
    if (u8?.buffer !== wasm.memory.buffer) {
      const b = wasm.memory.buffer;
      u8 = new Uint8Array(b); u32 = new Uint32Array(b); i32 = new Int32Array(b); f32 = new Float32Array(b); view = new DataView(b);
    }
  };
  const text = (at, length) => { fresh(); return decoder.decode(u8.subarray(at, length === undefined ? u8.indexOf(0, at) : at + length)); };
  const put = (s, at, room) => {  // as strncpy, but always with its end. Returns the length.
    fresh();
    const bytes = encoder.encode(s).subarray(0, Math.max(0, room - 1));
    if (room > 0) { u8.set(bytes, at); u8[at + bytes.length] = 0; }
    return bytes.length;
  };

  //
  // WASI: files that are only read, the time, and what is printed
  //
  const OK = 0, BADF = 8, INVAL = 28, NOENT = 44, NOSYS = 52, ROFS = 69, FILE = 4, DIR = 3;
  const open = new Map([[0, { type: 2 }], [1, { type: 2, line: '', to: s => print(s) }], [2, { type: 2, line: '', to: s => printErr(s) }], [3, { type: DIR, path: '' }]]);
  const clean = (base, path) => {
    const to = [];
    for (const p of (path.startsWith('/') ? path : base + '/' + path).split('/')) { if (p === '..') to.pop(); else if (p && p !== '.') to.push(p); }
    return to.join('/');
  };
  const find = path => files.has(path) ? { type: FILE, data: files.get(path) } : path === '' || [...files.keys()].some(f => f.startsWith(path + '/')) ? { type: DIR, path } : null;
  const stat = (f, at) => {
    fresh();
    u8.fill(0, at, at + 64);
    u8[at + 16] = f.type;
    view.setBigUint64(at + 24, 1n, true);
    view.setBigUint64(at + 32, BigInt(f.data?.length ?? 0), true);
  };
  const now = clock => BigInt(Math.round((clock === 0 ? performance.timeOrigin + performance.now() : performance.now()) * 1e6));
  const list = (all, at, bytes) => { fresh(); for (const s of all) { view.setUint32(at, bytes, true); at += 4; bytes += put(s, bytes, 1e6) + 1; } return OK; };
  const sizes = (all, count, bytes) => { fresh(); view.setUint32(count, all.length, true); view.setUint32(bytes, all.reduce((n, s) => n + encoder.encode(s).length + 1, 0), true); return OK; };
  const read = (fd, iov, n, got, from) => {
    fresh();
    const f = open.get(fd);
    if (!f) return BADF;
    let all = 0, at = from ?? f.at ?? 0;
    for (let i = 0; i < n && f.data; i++, iov += 8) {
      const part = f.data.subarray(at, at + view.getUint32(iov + 4, true));
      u8.set(part, view.getUint32(iov, true));
      at += part.length; all += part.length;
    }
    if (from === undefined) f.at = at;
    view.setUint32(got, all, true);
    return OK;
  };
  const wasi = {
    args_sizes_get: (n, bytes) => sizes(args, n, bytes), args_get: (at, bytes) => list(args, at, bytes),
    environ_sizes_get: (n, bytes) => sizes([], n, bytes), environ_get: () => OK,
    clock_time_get: (clock, _, at) => { fresh(); view.setBigUint64(at, now(clock), true); return OK; },
    clock_res_get: (_, at) => { fresh(); view.setBigUint64(at, 1000n, true); return OK; },
    random_get: (at, n) => { fresh(); for (let i = 0; i < n; i += 65536) crypto.getRandomValues(u8.subarray(at + i, at + Math.min(n, i + 65536))); return OK; },
    sched_yield: () => OK,
    // A page cannot wait: whoever wants to sleep wakes up at once.
    poll_oneoff: (from, to, n, got) => { fresh(); for (let i = 0; i < n; i++) { u8.fill(0, to + 32 * i, to + 32 * i + 32); u8.copyWithin(to + 32 * i, from + 48 * i, from + 48 * i + 8); u8[to + 32 * i + 10] = u8[from + 48 * i + 8]; } view.setUint32(got, n, true); return OK; },
    proc_exit: code => { throw new Exit(code); },
    fd_prestat_get: (fd, at) => { if (fd !== 3) return BADF; fresh(); view.setUint32(at, 0, true); view.setUint32(at + 4, 1, true); return OK; },
    fd_prestat_dir_name: (fd, at) => { fresh(); u8[at] = 47; return OK; },
    fd_fdstat_get: (fd, at) => { const f = open.get(fd); if (!f) return BADF; fresh(); u8.fill(0, at, at + 24); u8[at] = f.type; view.setBigUint64(at + 8, ~0n, true); view.setBigUint64(at + 16, ~0n, true); return OK; },
    fd_fdstat_set_flags: () => OK,
    fd_filestat_get: (fd, at) => { const f = open.get(fd); if (!f) return BADF; stat(f, at); return OK; },
    fd_close: fd => open.delete(fd) ? OK : BADF,
    fd_read: (fd, iov, n, got) => read(fd, iov, n, got), fd_pread: (fd, iov, n, at, got) => read(fd, iov, n, got, Number(at)),
    fd_seek: (fd, by, whence, at) => { const f = open.get(fd); if (!f?.data) return BADF; const to = Number(by) + (whence === 0 ? 0 : whence === 1 ? f.at ?? 0 : f.data.length); if (to < 0) return INVAL; f.at = to; fresh(); view.setBigUint64(at, BigInt(to), true); return OK; },
    fd_tell: (fd, at) => wasi.fd_seek(fd, 0n, 1, at),
    fd_write: (fd, iov, n, got) => {
      fresh();
      const f = open.get(fd);
      if (!f?.to) return BADF;
      let all = 0;
      for (let i = 0; i < n; i++, iov += 8) { const length = view.getUint32(iov + 4, true); f.line += text(view.getUint32(iov, true), length); all += length; }
      const lines = f.line.split('\n');
      f.line = lines.pop();
      for (const l of lines) f.to(l);
      view.setUint32(got, all, true);
      return OK;
    },
    path_open: (dir, _, path, length, how, r0, r1, flags, to) => {
      const base = open.get(dir), f = base && find(clean(base.path, text(path, length)));
      if (!f) return how & 1 ? ROFS : NOENT;
      let fd = 4;
      while (open.has(fd)) fd++;
      open.set(fd, f);
      view.setUint32(to, fd, true);
      return OK;
    },
    path_filestat_get: (dir, _, path, length, at) => { const base = open.get(dir), f = base && find(clean(base.path, text(path, length))); if (!f) return NOENT; stat(f, at); return OK; },
    path_readlink: () => INVAL,
  };
  class Exit extends Error { constructor(code) { super('exit ' + code); this.code = code; } }
  class Unwind extends Error { }

  //
  // OpenGL ES by WebGL: names are numbers, and those of a program's uniforms are its own
  //
  let gl = null, last = 1;
  const things = new Map(), id = o => { things.set(last, o); return last++; }, get = n => things.get(n) ?? null;
  const make = f => (n, at) => { for (let i = 0; i < n; i++) { const k = id(f()); fresh(); u32[(at >> 2) + i] = k; } };
  const drop = f => (n, at) => { fresh(); for (let i = 0; i < n; i++) { const k = u32[(at >> 2) + i]; if (get(k)) { f(get(k)); things.delete(k); } } };
  const spot = n => gl.program?.spots[n] ?? null;
  const floats = (at, n) => { fresh(); return f32.subarray(at >> 2, (at >> 2) + n); }, ints = (at, n) => { fresh(); return i32.subarray(at >> 2, (at >> 2) + n); };
  const info = (s, room, length, to) => { const n = put(s ?? '', to, room); if (length) i32[length >> 2] = n; };
  const state = name => {
    const v = gl.getParameter(name);
    if (typeof v === 'number' || typeof v === 'boolean') return [Number(v)];
    if (v === null) return [0];
    if (v.length !== undefined) return [...v].map(Number);
    for (const [k, o] of things) if (o === v) return [k];
    return [0];
  };
  const pixels = (type, format, width, height, at) => {
    if (!at) return null;
    fresh();
    const short = type === 0x8363 || type === 0x8033 || type === 0x8034, parts = { 0x1906: 1, 0x1909: 1, 0x1903: 1, 0x190A: 2, 0x8227: 2, 0x1907: 3, 0x1908: 4 }[format] ?? 4;
    const row = (width * (short ? 2 : parts * (type === 0x1406 ? 4 : 1)) + unpack - 1 & -unpack) * height;
    return type === 0x1406 ? f32.subarray(at >> 2, at + row >> 2) : short ? new Uint16Array(u8.buffer, at, row >> 1) : u8.subarray(at, at + row);
  };
  let unpack = 4;
  const GL = {
    glAttachShader: (p, s) => gl.attachShader(get(p), get(s)), glDetachShader: (p, s) => gl.detachShader(get(p), get(s)),
    glBindAttribLocation: (p, i, s) => gl.bindAttribLocation(get(p), i, text(s)),
    glBindBuffer: (t, b) => gl.bindBuffer(t, get(b)), glBindBufferBase: (t, i, b) => gl.bindBufferBase(t, i, get(b)), glBindFramebuffer: (t, b) => gl.bindFramebuffer(t, get(b)),
    glBindRenderbuffer: (t, b) => gl.bindRenderbuffer(t, get(b)), glBindTexture: (t, b) => gl.bindTexture(t, get(b)),
    glBufferData: (t, size, at, use) => { fresh(); if (at) gl.bufferData(t, u8.subarray(at, at + Number(size)), use); else gl.bufferData(t, Number(size), use); },
    glBufferSubData: (t, to, size, at) => { fresh(); gl.bufferSubData(t, Number(to), u8.subarray(at, at + Number(size))); },
    glCompileShader: s => gl.compileShader(get(s)), glLinkProgram: p => { const o = get(p); gl.linkProgram(o); o.spots = []; o.names = new Map(); }, glValidateProgram: p => gl.validateProgram(get(p)),
    glCreateProgram: () => id(gl.createProgram()), glCreateShader: t => id(gl.createShader(t)),
    glGenBuffers: make(() => gl.createBuffer()), glGenFramebuffers: make(() => gl.createFramebuffer()), glGenRenderbuffers: make(() => gl.createRenderbuffer()), glGenTextures: make(() => gl.createTexture()),
    glDeleteBuffers: drop(o => gl.deleteBuffer(o)), glDeleteFramebuffers: drop(o => gl.deleteFramebuffer(o)), glDeleteRenderbuffers: drop(o => gl.deleteRenderbuffer(o)), glDeleteTextures: drop(o => gl.deleteTexture(o)),
    glDeleteProgram: p => { gl.deleteProgram(get(p)); things.delete(p); }, glDeleteShader: s => { gl.deleteShader(get(s)); things.delete(s); }, glIsProgram: p => gl.isProgram(get(p)) ? 1 : 0,
    glDepthMask: on => gl.depthMask(!!on), glColorMask: (r, g, b, a) => gl.colorMask(!!r, !!g, !!b, !!a), glClearDepthf: d => gl.clearDepth(d),
    glDrawElements: (mode, n, type, at) => gl.drawElements(mode, n, type, at),
    glFramebufferRenderbuffer: (t, a, r, b) => gl.framebufferRenderbuffer(t, a, r, get(b)), glFramebufferTexture2D: (t, a, k, b, l) => gl.framebufferTexture2D(t, a, k, get(b), l),
    glGetAttribLocation: (p, s) => gl.getAttribLocation(get(p), text(s)),
    glGetUniformLocation: (p, s) => {
      const o = get(p), name = text(s);
      if (!o.names.has(name)) { const at = gl.getUniformLocation(o, name); o.names.set(name, at ? o.spots.push(at) - 1 : -1); }
      return o.names.get(name);
    },
    glGetIntegerv: (name, at) => { const v = state(name); fresh(); v.forEach((x, i) => { i32[(at >> 2) + i] = x; }); }, glGetBooleanv: (name, at) => { const v = state(name); fresh(); v.forEach((x, i) => { u8[at + i] = x ? 1 : 0; }); },
    glGetProgramiv: (p, name, at) => { const v = name === 0x8B84 ? (gl.getProgramInfoLog(get(p)) ?? '').length + 1 : Number(gl.getProgramParameter(get(p), name)); fresh(); i32[at >> 2] = v; },
    glGetShaderiv: (s, name, at) => { const v = name === 0x8B84 ? (gl.getShaderInfoLog(get(s)) ?? '').length + 1 : Number(gl.getShaderParameter(get(s), name)); fresh(); i32[at >> 2] = v; },
    glGetProgramInfoLog: (p, room, length, to) => info(gl.getProgramInfoLog(get(p)), room, length, to), glGetShaderInfoLog: (s, room, length, to) => info(gl.getShaderInfoLog(get(s)), room, length, to),
    glGetVertexAttribiv: (i, name, at) => { const v = gl.getVertexAttrib(i, name); fresh(); i32[at >> 2] = Number(v) || 0; },
    glGetUniformBlockIndex: (p, s) => gl.getUniformBlockIndex(get(p), text(s)), glUniformBlockBinding: (p, i, b) => gl.uniformBlockBinding(get(p), i, b),
    glPixelStorei: (name, v) => { if (name === 0x0CF5) unpack = v; gl.pixelStorei(name, v); },
    glReadPixels: (x, y, w, h, format, type, at) => gl.readPixels(x, y, w, h, format, type, pixels(type, format, w, h, at)),
    glShaderSource: (s, n, strings, lengths) => { fresh(); let all = ''; for (let i = 0; i < n; i++) { const length = lengths ? i32[(lengths >> 2) + i] : -1; all += text(u32[(strings >> 2) + i], length < 0 ? undefined : length); } gl.shaderSource(get(s), all); },
    glTexImage2D: (t, l, inside, w, h, border, format, type, at) => gl.texImage2D(t, l, inside, w, h, border, format, type, pixels(type, format, w, h, at)),
    glTexSubImage2D: (t, l, x, y, w, h, format, type, at) => gl.texSubImage2D(t, l, x, y, w, h, format, type, pixels(type, format, w, h, at)),
    glUniform1f: (n, a) => gl.uniform1f(spot(n), a), glUniform2f: (n, a, b) => gl.uniform2f(spot(n), a, b), glUniform3f: (n, a, b, c) => gl.uniform3f(spot(n), a, b, c), glUniform4f: (n, a, b, c, d) => gl.uniform4f(spot(n), a, b, c, d),
    glUniform1i: (n, a) => gl.uniform1i(spot(n), a),
    glUseProgram: p => { gl.program = get(p); gl.useProgram(gl.program); },
    glVertexAttribPointer: (i, n, type, norm, stride, at) => gl.vertexAttribPointer(i, n, type, !!norm, stride, at),
  };
  for (const n of [1, 2, 3, 4]) {
    GL[`glUniform${n}fv`] = (at, count, from) => gl[`uniform${n}fv`](spot(at), floats(from, n * count));
    GL[`glUniform${n}iv`] = (at, count, from) => gl[`uniform${n}iv`](spot(at), ints(from, n * count));
    if (n > 1) GL[`glUniformMatrix${n}fv`] = (at, count, turned, from) => gl[`uniformMatrix${n}fv`](spot(at), !!turned, floats(from, n * n * count));
  }
  // All others have numbers only, and the same name but for its gl.
  // ftlc gives addresses, and what is `long` in C, as 64 bits.
  const small = v => typeof v === 'bigint' ? Number(v) : v;
  const narrow = f => f && ((a, b, c, d, e, g, h, i, j) => f(small(a), small(b), small(c), small(d), small(e), small(g), small(h), small(i), small(j)));
  const plain = name => { const own = name[2].toLowerCase() + name.slice(3); return (a, b, c, d, e, g) => gl[own](a, b, c, d, e, g) ?? 0; };

  //
  // The window, which is the canvas, and what somebody does with it
  //
  const events = [], RESIZED = 1, MOVED = 2, PRESSED = 3, RELEASED = 4, WHEEL = 5, KEY_DOWN = 6, KEY_UP = 7, FOCUS = 8, VISIBLE = 9;
  let width = 0, height = 0, whole = false;
  const resize = () => { const r = globalThis.devicePixelRatio || 1; canvas.width = Math.max(1, Math.round(width * r)); canvas.height = Math.max(1, Math.round(height * r)); };
  const place = e => { const r = canvas.getBoundingClientRect(); return [(e.clientX - r.x) * width / (r.width || 1), (e.clientY - r.y) * height / (r.height || 1)]; };
  // By the place of a key, as USB's numbers and SDL's
  const keys = { Enter: 40, Escape: 41, Backspace: 42, Tab: 43, Space: 44, Minus: 45, Equal: 46, BracketLeft: 47, BracketRight: 48, Backslash: 49, Semicolon: 51, Quote: 52, Backquote: 53, Comma: 54, Period: 55, Slash: 56, CapsLock: 57,
    PrintScreen: 70, ScrollLock: 71, Pause: 72, Insert: 73, Home: 74, PageUp: 75, Delete: 76, End: 77, PageDown: 78, ArrowRight: 79, ArrowLeft: 80, ArrowDown: 81, ArrowUp: 82, NumLock: 83, NumpadDivide: 84, NumpadMultiply: 85,
    NumpadSubtract: 86, NumpadAdd: 87, NumpadEnter: 88, NumpadDecimal: 99, Digit0: 39, Numpad0: 98, IntlBackslash: 100, ContextMenu: 101, ControlLeft: 224, ShiftLeft: 225, AltLeft: 226, MetaLeft: 227, ControlRight: 228, ShiftRight: 229, AltRight: 230, MetaRight: 231 };
  for (let i = 0; i < 26; i++) keys['Key' + String.fromCharCode(65 + i)] = 4 + i;
  for (let i = 1; i < 10; i++) { keys['Digit' + i] = 29 + i; keys['Numpad' + i] = 88 + i; }
  for (let i = 1; i < 13; i++) keys['F' + i] = 57 + i;
  const listen = () => {
    const key = (kind, e) => {
      const scan = e.isComposing ? undefined : keys[e.code];
      if (scan === undefined) return;
      events.push([kind, scan, e.repeat ? 1 : 0, (e.shiftKey ? 1 : 0) | (e.ctrlKey ? 0x40 : 0) | (e.altKey ? 0x100 : 0) | (e.metaKey ? 0x400 : 0)]);
      // Those of the browser stay with it.
      if (!e.ctrlKey && !e.metaKey && !e.altKey && !/^F(5|11|12)$/.test(e.code)) e.preventDefault();
    };
    addEventListener('keydown', e => key(KEY_DOWN, e)); addEventListener('keyup', e => key(KEY_UP, e));
    canvas.style.touchAction = 'none';
    canvas.addEventListener('pointermove', e => { if (e.isPrimary) events.push([MOVED, ...place(e)]); });
    let clicks = 0, before = -1e9;
    canvas.addEventListener('pointerdown', e => {
      if (!e.isPrimary && e.pointerType !== 'mouse') return;
      canvas.focus(); canvas.setPointerCapture(e.pointerId);
      clicks = e.timeStamp - before < 400 ? clicks + 1 : 1; before = e.timeStamp;
      events.push([MOVED, ...place(e)], [PRESSED, ...place(e), e.button + 1, clicks]);
      e.preventDefault();
    });
    for (const kind of ['pointerup', 'pointercancel']) canvas.addEventListener(kind, e => { if (e.isPrimary) events.push([RELEASED, ...place(e), Math.max(0, e.button) + 1, clicks]); });
    canvas.addEventListener('wheel', e => { const by = e.deltaMode === 0 ? 100 : e.deltaMode === 1 ? 3 : 1; events.push([WHEEL, ...place(e), e.deltaX / by, -e.deltaY / by]); e.preventDefault(); }, { passive: false });
    // The page may have given it a place of its own, or else it is as large as that.
    new ResizeObserver(() => {
      const r = canvas.getBoundingClientRect();
      if (r.width > 0 && whole) { width = Math.round(r.width); height = Math.round(r.height); resize(); events.push([RESIZED, width, height]); }
    }).observe(canvas);
    addEventListener('resize', () => { if (Math.round(width * devicePixelRatio) !== canvas.width) { resize(); events.push([RESIZED, width, height]); } });
    addEventListener('focus', () => events.push([FOCUS, 1])); addEventListener('blur', () => events.push([FOCUS, 0]));
    document.addEventListener('visibilitychange', () => events.push([VISIBLE, document.hidden ? 0 : 1]));
  };

  let turning = 0, sound = null;
  const stopped = e => {
    turning = 0;
    sound?.close(); sound = null;
    if (e instanceof Exit) { if (e.code) M.onAbort?.('exit ' + e.code); return; }
    printErr(String(e?.stack ?? e));
    M.onAbort?.(String(e));
  };
  const picture = () => {
    if (!turning) return;
    turning = requestAnimationFrame(picture);
    try { wasm.picture(); } catch (e) { cancelAnimationFrame(turning); stopped(e); }
  };
  const page = {
    gl_string: (name, to, room) => {
      const two = gl instanceof (globalThis.WebGL2RenderingContext ?? Object), own = gl.getParameter(name);
      put(name === gl.VERSION ? `OpenGL ES ${two ? '3.0' : '2.0'} (${own})` : name === 0x1F03 ? gl.getSupportedExtensions().map(s => 'GL_' + s).join(' ') : name === 0x8B8C ? `OpenGL ES GLSL ES ${two ? '3.00' : '1.00'} (${own})` : own ?? '', to, room);
    },
    gl_context: (w, h, alpha, samples) => {
      const how = { alpha: alpha > 0, antialias: samples > 0, depth: true, stencil: true, powerPreference: 'high-performance' };
      gl ??= canvas.getContext('webgl2', how) ?? canvas.getContext('webgl', how);
      if (!gl) return 0;
      M.ctx = gl;
      for (const e of gl.getSupportedExtensions()) if (!/^WEBGL_(debug|lose)/.test(e)) gl.getExtension(e);
      return gl instanceof (globalThis.WebGL2RenderingContext ?? Object) ? 2 : 1;
    },
    canvas_size: side => side ? canvas.height : canvas.width,
    set_size: (w, h) => {
      width = w; height = h;
      // Does the page's style give it a size, whatever its own is? Then it is as large as that, and follows it.
      canvas.style.width = canvas.style.height = ''; canvas.width = 11; canvas.height = 7;
      const r = canvas.getBoundingClientRect();
      whole = Math.abs(r.width - 11) > 1;
      if (!whole) { canvas.style.width = w + 'px'; canvas.style.height = h + 'px'; }
      resize();
    },
    run: code => Number(new Function(text(code))()) || 0,
    loop: (on, infinite) => { if (on && !turning) turning = requestAnimationFrame(picture); if (!on) { cancelAnimationFrame(turning); turning = 0; } if (infinite) throw new Unwind(); },
    event: at => { const e = events.shift(); if (!e) return 0; fresh(); for (let i = 1; i < e.length; i++) view.setFloat64(at + 8 * (i - 1), e[i], true); return e[0]; },
    ticks: () => performance.now(),
    cursor: kind => { canvas.style.cursor = kind < 0 ? 'none' : ({ 1: 'text', 2: 'wait', 3: 'crosshair', 11: 'pointer' })[kind] ?? 'default'; },
    whole_display: on => { (on ? document.documentElement.requestFullscreen?.() : document.fullscreenElement && document.exitFullscreen())?.catch?.(() => { }); },
    open_page: address => { globalThis.open(text(address), '_blank', 'noopener'); },
    audio_open: (rate, frames) => {
      try {
        sound = new AudioContext({ sampleRate: rate });
        const node = sound.createScriptProcessor(frames, 0, 2);
        node.onaudioprocess = e => {
          if (!sound?.playing) return;
          const at = Number(wasm.sound()) >> 2;
          fresh();
          const left = e.outputBuffer.getChannelData(0), right = e.outputBuffer.getChannelData(1);
          for (let i = 0; i < left.length; i++) { left[i] = f32[at + 2 * i]; right[i] = f32[at + 2 * i + 1]; }
        };
        node.connect(sound.destination);
        // Until somebody has touched the page it may be silent.
        const wake = () => { if (sound?.state === 'suspended') sound.resume(); };
        for (const kind of ['pointerdown', 'keydown']) addEventListener(kind, wake);
        return 1;
      } catch (e) { printErr('no sound: ' + e); return 0; }
    },
    audio_close: () => { sound?.close(); sound = null; },
    audio_pause: on => { if (sound) sound.playing = !on; },
    memory: () => (navigator.deviceMemory ?? 2) * 1024,
  };

  M.cwrap = name => (...a) => wasm[name](...a);
  M.setStatus ??= () => { };
  globalThis.callMain = (given = []) => {
    args = ['/' + source.split('/').pop(), ...given];
    try { wasm._start(); } catch (e) { if (!(e instanceof Unwind)) stopped(e); }
  };
  (async () => {
    const load = async (from, at) => { const r = await fetch(from); if (!r.ok) throw new Error(`${from}: ${r.status}`); files.set(at, new Uint8Array(await r.arrayBuffer())); };
    const code = fetch(source + '.wasm').then(async r => { if (!r.ok) throw new Error(`${source}.wasm: ${r.status}`); return WebAssembly.compile(await r.arrayBuffer()); });
    [module] = await Promise.all([code, ...Object.entries(globalThis.FTLC_FILES ?? {}).map(([at, from]) => load(new URL(from, source).href, at))]);
    const imports = {};
    for (const { module: from, name } of WebAssembly.Module.imports(module)) {
      const own = from === 'gl' ? narrow(GL[name] ?? plain(name)) : from === 'page' ? narrow(page[name]) : wasi[name];
      (imports[from] ??= {})[name] = own ?? ((...a) => { printErr(`not in a page: ${name}(${a.join(', ')})`); return NOSYS; });
    }
    wasm = (await WebAssembly.instantiate(module, imports)).exports;
    listen();
    M.setStatus('');
    M.onRuntimeInitialized?.();
    if (!M.noInitialRun) callMain(M.arguments ?? []);
  })().catch(stopped);
})();
