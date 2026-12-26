/* SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 * 执行实际网页脚本，验证目录操作与三类上传。/ Exercise the real page script for browsing, editing, and three uploads.
 */
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const html = fs.readFileSync('components/read_pico_transfer/upload.html', 'utf8');
const source = html.match(/<script>([\s\S]*?)<\/script>/)[1];
const flush = () => new Promise(resolve => setImmediate(resolve));

class Element {
  constructor() {
    this.children = []; this.dataset = {}; this.value = ''; this.files = []; this.history = [];
    this.classList = {toggle() {}};
  }
  set textContent(text) { this.text = String(text); this.children = []; this.history.push(this.text); }
  get textContent() { return this.text || ''; }
  set innerHTML(_) { throw Error('Do not parse file names as HTML'); }
  append(...children) { this.children.push(...children); }
  replaceChildren(...children) { this.children = children; }
  showModal() { this.open = true; }
  close() { this.open = false; }
  focus() {}
  getContext() { return {setTransform() {}, fillRect() {}, drawImage() {}, fillText() {}}; }
  getBoundingClientRect() { return {width: 260}; }
  setPointerCapture() {}
  toBlob(resolve) { assert.equal(this.width, 684); assert.equal(this.height, 1216); resolve({size: 120000}); }
}

async function setup({responses = [], confirmations = [true], mode = 'ap'} = {}) {
  const nodes = new Map();
  const sections = ['book', 'music', 'font', 'picture', 'file'].map(kind => {
    const section = new Element();
    section.dataset.kind = kind;
    const input = new Element(), result = new Element(), send = new Element();
    section.querySelector = selector => selector === 'input' ? input : selector === '.result' ? result : send;
    section.input = input; section.result = result; section.send = send;
    return section;
  });
  const document = {
    getElementById(id) { if (!nodes.has(id)) nodes.set(id, new Element()); return nodes.get(id); },
    createElement() { return new Element(); },
    querySelectorAll(selector) { return selector === '.upload' ? sections : [...nodes.values(), ...sections.flatMap(s => [s.input, s.send])]; },
  };
  const state = {gets: [], mutations: [], sent: [], signature: '慢慢阅读', signatures: [], clock: 0, timers: new Map()};
  const fetch = async (url, options = {}) => {
    if(url === '/signature') { if(options.method === 'POST') {state.signature=options.body;state.signatures.push(options.body);}return {status:200,json:async()=>({signature:state.signature,ok:true})}; }
    if (url === '/info') return {status: 200, json: async () => ({
      mode, is_flash: false, free_bytes: 100000000, file_limit: 0,
    })};
    if (url.startsWith('/files?')) {
      state.gets.push(url);
      const path = new URL('http://pico' + url).searchParams.get('path') || '';
      const items = path ? [{name: '封面.jpg', directory: false, size: 1200000}]
        : [{name: 'books', directory: true, size: 0}, {name: 'readme.txt', directory: false, size: 12}];
      return {status: 200, json: async () => ({path, total: items.length, pages: 1, items})};
    }
    if (url === '/files' && options.method === 'POST') {
      state.mutations.push(JSON.parse(options.body));
      return {status: 200, json: async () => ({ok: true})};
    }
    throw Error('Unexpected fetch: ' + url);
  };
  class XHR {
    constructor() { this.upload = {}; }
    open(method, url) { assert.equal(method, 'PUT'); this.url = url; }
    send(file) {
      state.sent.push({url: this.url, file});
      state.clock+=1000;
      this.upload.onprogress({loaded: file.size/2, total: file.size});
      state.clock+=1000;
      this.upload.onprogress({loaded: file.size, total: file.size});
      const response = responses.shift() || {status: 200, body: {ok: true}};
      queueMicrotask(() => {
        state.clock+=1000;
        for(const paint of state.timers.values())paint();
        if(response.failure){this['on'+response.failure]();return;}
        this.status = response.status; this.responseText = response.raw ?? JSON.stringify(response.body);
        this.onload();
      });
    }
  }
  class ImageMock {
    naturalWidth = 1200;
    naturalHeight = 1600;
    set src(value) { this.url = value; queueMicrotask(() => this.onload()); }
  }
  const context = vm.createContext({document, fetch, XMLHttpRequest: XHR, TextEncoder, URL,
    Image: ImageMock, performance: {now: () => state.clock},
    setInterval: paint => {const id=state.timers.size+1;state.timers.set(id,paint);return id},
    clearInterval: id => state.timers.delete(id),
    confirm: () => confirmations.length ? confirmations.shift() : true});
  context.URL = {createObjectURL: () => 'blob:test', revokeObjectURL() {}};
  vm.runInContext(source, context);
  await flush(); await flush();
  return {nodes, sections, state, context};
}

(async () => {
  assert.match(html, /Duyệt thẻ nhớ TF/);
  assert.doesNotMatch(html, /图片对比|编辑书架名称/);
  let t = await setup();
  assert.match(t.nodes.get('storage').textContent, /Thẻ TF đã sẵn sàng/);
  assert.equal(t.nodes.get('entries').children.length, 2);
  const folder = t.nodes.get('entries').children[0];
  folder.children[0].children[0].onclick();
  await flush(); await flush();
  assert.equal(t.nodes.get('path').textContent, '/books');
  assert.match(t.state.gets.at(-1), /path=books/);
  const item = t.nodes.get('entries').children[0];
  const rename = item.children[1].children[0];
  rename.onclick();
  t.nodes.get('editorName').value = 'Bìa mới.jpg';
  await t.nodes.get('editorConfirm').onclick();
  assert.deepEqual(t.state.mutations[0], {action: 'rename', path: 'books/封面.jpg', target: 'books/Bìa mới.jpg'});
  t.nodes.get('newFolder').onclick();
  t.nodes.get('editorName').value = 'Thư mục mới';
  await t.nodes.get('editorConfirm').onclick();
  assert.deepEqual(t.state.mutations[1], {action: 'mkdir', path: 'books', target: 'books/Thư mục mới'});
  item.children[1].children[1].onclick();
  t.nodes.get('editorName').value = 'Bìa bản sao.jpg';
  await t.nodes.get('editorConfirm').onclick();
  assert.deepEqual(t.state.mutations[2], {action: 'copy', path: 'books/封面.jpg', target: 'books/Bìa bản sao.jpg'});
  item.children[1].children[2].onclick();
  await t.nodes.get('editorConfirm').onclick();
  assert.deepEqual(t.state.mutations[3], {action: 'delete', path: 'books/封面.jpg'});
  for (const [kind, name, endpoint] of [
    ['book', 'Đắc Nhân Tâm.epub', '/upload'],
    ['music', 'Lofi Đọc Sách.mp3', '/music-upload'],
    ['font', 'Literata-Regular.ttf', '/font-upload'],
    ['picture', 'Ảnh bìa.jpeg', '/image-upload'],
  ]) {
    const section = t.sections.find(s => s.dataset.kind === kind);
    section.input.files = [{name, size: 1200000}];
    await section.send.onclick();
    assert.match(t.state.sent.at(-1).url, new RegExp('^' + endpoint));
    assert.match(section.result.textContent, /Đã lưu/);
    assert.match(section.result.textContent, /400 KB\/s · Đã dùng 3.0 giây/);
    const sent=section.result.history.findIndex(text=>text.startsWith('Đang chờ máy xác nhận'));
    const saved=section.result.history.findIndex(text=>text.startsWith('Đã lưu'));
    assert(sent>=0&&saved>sent);
    assert.match(section.result.history[sent], /600 KB\/s · Đã dùng 2.0 giây/);
    assert(section.result.history.some(text=>text.startsWith('Đang chờ máy xác nhận')&&text.endsWith('400 KB/s · Đã dùng 3.0 giây')));
    assert.equal(t.state.timers.size,0);
  }
  for(const response of [{failure:'error'},{failure:'abort'},{status:200,raw:'invalid JSON'}]){
    t=await setup({responses:[response]});
    const section=t.sections.find(s=>s.dataset.kind==='font');
    section.input.files=[{name:'test.ttf',size:1200000}];
    await section.send.onclick();
    assert.equal(t.state.timers.size,0);
    assert(!section.result.textContent.startsWith('Đã lưu'));
    assert(!section.send.disabled&&!section.input.disabled);
  }
  t = await setup({responses: [{status: 409, body: {error: 'File trùng tên đã tồn tại'}}, {status: 200, body: {ok: true}}]});
  const picSection = t.sections.find(s => s.dataset.kind === 'picture');
  picSection.input.files = [{name: 'trung-ten.png', size: 100}];
  await picSection.send.onclick();
  assert.match(t.state.sent[1].url, /overwrite=1/);
  // AP/STA share the same entry, directory target and serial multi-file uploads.
  for (const mode of ['ap', 'sta']) {
    t = await setup({mode});
    assert.equal(t.nodes.get('signatureText').value,'慢慢阅读');
    t.nodes.get('signatureText').value='Đọc sách Mstupid';await t.nodes.get('signatureSave').onclick();assert.equal(t.state.signature,'Đọc sách Mstupid');
    t.nodes.get('signatureText').value='';await t.nodes.get('signatureSave').onclick();assert.equal(t.state.signature,'');
    t.nodes.get('signatureText').value='ữ'.repeat(32);await t.nodes.get('signatureSave').onclick();assert.equal(t.state.signatures.length,2);

    const generic = t.sections.find(s => s.dataset.kind === 'file');
    generic.input.files = [{name: 'README', size: 0}, {name: 'Cập nhật %+#.bin', size: 32}, {name: '.env', size: 17}];
    await generic.send.onclick();
    assert.equal(t.state.sent.length, 3);
    assert.deepEqual(t.state.sent.map(s => new URL('http://pico' + s.url).searchParams.get('path')), ['README', 'Cập nhật %+#.bin', '.env']);
    assert.match(generic.result.textContent, /Đã lưu 3 file vào \/$/);
    t.nodes.get('entries').children[0].children[0].children[0].onclick();
    await flush(); await flush();
    generic.input.files = [{name: 'Tài liệu tiếng Việt', size: 100}];
    await generic.send.onclick();
    assert.equal(new URL('http://pico' + t.state.sent.at(-1).url).searchParams.get('path'), 'books/Tài liệu tiếng Việt');
    assert.match(generic.result.textContent, /Đã lưu \/books\/Tài liệu tiếng Việt/);
  }
  for(const response of [{failure:'error'},{failure:'abort'},{status:200,raw:'invalid JSON'}]){
    t=await setup({responses:[response]});
    const section=t.sections.find(s=>s.dataset.kind==='font');
    section.input.files=[{name:'test.ttf',size:1200000}];
    await section.send.onclick();
    assert.equal(t.state.timers.size,0);
    assert(!section.result.textContent.startsWith('Đã lưu'));
    assert(!section.send.disabled&&!section.input.disabled);
  }
  t = await setup({responses: [{status: 409, body: {error: 'File trùng tên đã tồn tại'}}, {status: 200, body: {ok: true}}]});
  const generic = t.sections.find(s => s.dataset.kind === 'file');
  generic.input.files = [{name: 'update.bin', size: 32}];
  await generic.send.onclick();
  assert.match(t.state.sent[1].url, /^\/file-upload\?path=.+&overwrite=1$/);
  t = await setup({mode: 'sta'});
  assert.equal(t.nodes.get('entries').children.length, 2);
  t.nodes.get('entries').children[1].children[1].children[1].onclick();
  t.nodes.get('editorName').value = 'readme (bản sao).txt';
  await t.nodes.get('editorConfirm').onclick();
  assert.deepEqual(t.state.mutations[0], {action: 'copy', path: 'readme.txt', target: 'readme (bản sao).txt'});
  t.nodes.get('wallpaperFile').files = [{name: 'photo.heic', size: 3000000}];
  t.nodes.get('wallpaperFile').onchange();
  await flush();
  assert.equal(t.nodes.get('wallpaperSend').disabled, false);
  t.nodes.get('cropZoom').value = '1.5';
  t.nodes.get('cropZoom').oninput();
  const beforeDrag = vm.runInContext('[cropX,cropY]', t.context);
  t.nodes.get('cropPreview').onpointerdown({pointerId: 1, clientX: 100, clientY: 100});
  t.nodes.get('cropPreview').onpointermove({pointerId: 1, clientX: 120, clientY: 90});
  t.nodes.get('cropPreview').onpointerup();
  const afterDrag = vm.runInContext('[cropX,cropY]', t.context);
  assert.notDeepEqual(afterDrag, beforeDrag);
  await t.nodes.get('wallpaperSend').onclick();
  assert.match(t.state.sent.at(-1).url, /^\/image-upload\?name=mstupid-wallpaper-.+&wallpaper=1$/);
  assert.match(t.nodes.get('wallpaperResult').textContent, /Đã đặt làm hình nền khóa màn hình/);
  console.log('transfer web interaction tests passed');
})().catch(error => { console.error(error); process.exitCode = 1; });
