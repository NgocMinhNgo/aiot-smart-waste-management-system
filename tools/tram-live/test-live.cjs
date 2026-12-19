const {JSDOM}=require('jsdom');
const fs=require('fs'),assert=require('assert').strict;
const dom=new JSDOM(fs.readFileSync(require('path').join(__dirname,'TramLive.html'),'utf8'),{runScripts:'outside-only'});
const win=dom.window;
let blobs=[]
win.URL.createObjectURL=b=>{blobs.push(b);return 'blob:test'+blobs.length}
win.URL.revokeObjectURL=()=>{}
const t=win.eval(win.document.querySelector('script').textContent+'\n;({parse,$})')
function cam(s){t.parse(s,'cam')}
function dev(s){t.parse(s,'dev')}
cam('SBJ 1 ~ 4 0 ffd8')
dev('[sort] 1-3: classify')
cam('I classify: bench event=1-3 label=recyclable confidence=509 jpeg_bytes=4 capture_ms=59 decode_ms=12 preprocess_ms=52 model_ms=603')
cam('SBJ 2 1-3 4 0 ffd8')
cam('SBJ 1 ~ 4 2 ffd9')
assert.equal(blobs.length,0)
cam('SBJ 2 1-3 4 2 ffd9')
assert.equal(t.$('shot').src,'blob:test1')
cam('SBJ 3 ~ 4 0 ffd8ffd9')
assert.equal(t.$('preview').src,'blob:test2')
assert.equal(t.$('shot').src,'blob:test1')
assert(t.$('timing').textContent.includes('726 ms'))
assert(t.$('label').textContent.includes('50.9%'))
dev('[sort] {"eventId":"1-3","label":"recyclable","confidence":0.509,"outcome":"sorted"}')
assert(t.$('msg').textContent.includes('90°'))
assert(t.$('msg').textContent.includes('sorted'))
cam('SBJ 4 1-2 4 0 ffd8ffd9')
assert.equal(blobs.length,2)
cam('I classify: bench event=1-4 label=organic confidence=965 jpeg_bytes=4 capture_ms=59 decode_ms=12 preprocess_ms=52 model_ms=603')
assert.equal(t.$('shot').src,'')
dev('[sort] {"eventId":"1-4","outcome":"rejected","reason":"full"}')
assert(t.$('msg').textContent.includes('Bỏ qua'))
dom.window.close(); console.log('UI checks passed')