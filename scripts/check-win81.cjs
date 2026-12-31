// Node.js 18+. Inspect trusted x86 build outputs without loading the binaries.
// Usage: node scripts/check-win81.cjs <WinExports nt63_x86 directory> <extracted x86 KB2999226 directory> [exe or dll ...]
const fs = require('node:fs');
const path = require('node:path');
const [reference, update, ...files] = process.argv.slice(2);
if (!reference || !fs.existsSync(path.join(reference, 'kernel32.dll.json'))) {
    throw new Error('Pass the WinExports data/exports/nt63_x86 directory');
}
if (JSON.parse(fs.readFileSync(path.join(reference,'kernel32.dll.json'))).Version !== '6.3.9600.16384-I386') {
    throw new Error('Expected the Windows 8.1 x86 RTM reference');
}
if (!files.length) {
    files.push('dist/win32/aj.exe', 'dist/compare/aj-win32.exe', 'dist/compare/aj-fltk.exe');
    for (const name of fs.readdirSync('runtime/win32')) {
        if (/\.dll$/i.test(name)) files.push(path.join('runtime/win32',name));
    }
}

function readPe(file) {
    const b = fs.readFileSync(file);
    const u16 = i => b.readUInt16LE(i);
    const u32 = i => b.readUInt32LE(i);
    const pe = u32(60), opt = pe + 24;
    if (u32(pe) !== 0x4550 || u16(pe+4) !== 0x14c || u16(opt) !== 0x10b)
        throw new Error('Expected PE32 x86: ' + file);
    const sections = Array.from({length: u16(pe+6)}, (_,i) => opt + u16(pe+20) + 40*i);
    function offset(rva) {
        if (rva < u32(opt+60)) return rva;
        for (const s of sections) {
            const delta = rva - u32(s+12);
            if (delta >= 0 && delta < u32(s+16)) return u32(s+20) + delta;
        }
        throw new Error('Invalid RVA in ' + file);
    }
    function string(rva) {
        const i = offset(rva), end = b.indexOf(0,i);
        if (end < 0) throw new Error('Invalid string in ' + file);
        return b.toString('ascii',i,end);
    }
    const directory = i => i < u32(opt+92) ? u32(opt+96+8*i) : 0;
    const exports = new Set(), imports = [];
    if (directory(0)) {
        const d = offset(directory(0));
        for (let i=0; i<u32(d+20); i++) {
            if (u32(offset(u32(d+28))+4*i)) exports.add('#'+(u32(d+16)+i));
        }
        for (let i=0; i<u32(d+24); i++) exports.add(string(u32(offset(u32(d+32))+4*i)));
    }
    for (const delay of [false,true]) {
        const address = directory(delay ? 13 : 1);
        if (!address) continue;
        for (let d=offset(address); u32(d+(delay ? 4 : 12)); d+=delay ? 32 : 20) {
            // Legacy delay descriptors may store virtual addresses instead of RVAs.
            const base = delay && !(u32(d)&1) ? u32(opt+28) : 0;
            const dll = string(u32(d+(delay ? 4 : 12))-base).toLowerCase();
            const table = delay ? u32(d+16) : u32(d) || u32(d+16);
            for (let t=offset(table-base); u32(t); t+=4) {
                const entry = u32(t);
                const name = entry >>> 31 ? '#'+(entry & 65535) : string(entry-base+2);
                imports.push({dll,name,delay});
            }
        }
    }
    return {file,imports,exports,subsystem:[u16(opt+48),u16(opt+50)]};
}

const binaries = files.map(readPe);
const local = new Map(binaries.map(pe => [path.basename(pe.file).toLowerCase(),pe.exports]));
// KB2999226 is a reference, never load or install it. Compare against its x86 API forwarders.
const crt = new Map();
function readUpdate(dir) {
    for (const item of fs.readdirSync(dir, {withFileTypes:true})) {
        const file = path.join(dir,item.name);
        if (item.isDirectory()) readUpdate(file);
        else if (/^api-ms-win-crt-.*\.dll$/i.test(item.name))
            crt.set(item.name.toLowerCase(),readPe(file).exports);
    }
}
if (update) readUpdate(update);
// Both API sets map to combase in Windows 8 x86 and 8.1 x64. Verify actual 8.1 x86 exports.
const winrt = new Set(['api-ms-win-core-winrt-l1-1-0.dll','api-ms-win-core-winrt-string-l1-1-0.dll']);
const system = new Map();
const issues = new Map();
let failures = 0;
let total = 0, delayed = 0;
for (const pe of binaries) {
    const [major,minor] = pe.subsystem;
    if (major > 6 || (major === 6 && minor > 3)) {
        console.error('Subsystem too new:', pe.file);
        failures++;
    }
    const counts = {system:0, bundled:0, ucrt:0, unknown:0, missing:0};
    for (const {dll,name,delay} of pe.imports) {
        total++;
        if (delay) delayed++;
        if (!local.has(dll) && !system.has(dll)) {
            const json = path.join(reference,(winrt.has(dll) ? 'combase.dll' : dll)+'.json');
            const list = fs.existsSync(json) ? JSON.parse(fs.readFileSync(json)).exports : null;
            system.set(dll, list && new Set(list.flatMap(e => [e.name,'#'+e.ordinal])));
        }
        const symbols = local.get(dll) || crt.get(dll) || system.get(dll);
        const type = !symbols ? 'unknown' : !symbols.has(name) ? 'missing' :
            local.has(dll) ? 'bundled' : crt.has(dll) ? 'ucrt' : 'system';
        counts[type]++;
        if (type === 'missing' || type === 'unknown') {
            const key = [type,delay ? 'delay' : 'direct',dll].join(' ');
            if (!issues.has(key)) issues.set(key, new Map());
            const group = issues.get(key);
            if (!group.has(name)) group.set(name,new Set());
            group.get(name).add(path.basename(pe.file));
            if (type === 'missing' && !delay) failures++;
        }
    }
    console.log(path.basename(pe.file),major+'.'+minor,pe.imports.length,'delay',pe.imports.filter(i=>i.delay).length,counts);
}
for (const [key,group] of issues) {
    console.log(key,group.size);
    for (const [name,owners] of group) console.log(' ',name,[...owners].join(','));
}
console.log({files:binaries.length,total,delayed,failures,unresolvedGroups:issues.size});
if (failures) process.exitCode = 1;
else if (issues.size) process.exitCode = 2;
