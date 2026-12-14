#!/usr/bin/env node
// Извлечь один файл из ресурсов Qt (rcc), вкомпилированных в exe/dll, не запуская бинарник.
//   node qrc-extract-file.js <binary> <resourcePath> [outFile]
//   resourcePath: "AgentinoMain.qml" или "qml/AgentinoMain.qml" (путь внутри ресурсов, без ":/")
const fs = require('fs');
const zlib = require('zlib');

const [binPath, resPath, outFile] = process.argv.slice(2);
if (!binPath || !resPath) {
    console.error('usage: node qrc-extract-file.js <binary> <resourcePath> [outFile]');
    process.exit(1);
}
const wanted = resPath.replace(/^:?\/+/, '');
const fileName = wanted.split('/').pop();
const buf = fs.readFileSync(binPath);
const u16 = p => buf.readUInt16BE(p), u32 = p => buf.readUInt32BE(p);

// Хеш имени, как qt_hash в Qt
function qtHash(s) {
    let h = 0;
    for (const ch of s) {
        h = ((h << 4) + ch.charCodeAt(0)) >>> 0;
        h = ((h ^ ((h & 0xf0000000) >>> 23)) & 0x0fffffff) >>> 0;
    }
    return h;
}

// Запись таблицы имён: [u16 длина][u32 хеш][UTF-16BE]
function readName(p) {
    if (p < 0 || p + 6 > buf.length) return null;
    const len = u16(p);
    if (!len || len > 1024 || p + 6 + len * 2 > buf.length) return null;
    let s = '';
    for (let i = 0; i < len; i++) s += String.fromCharCode(u16(p + 6 + i * 2));
    return qtHash(s) === u32(p + 2) ? s : null;
}

function* findAll(needle) {
    for (let i = buf.indexOf(needle); i >= 0; i = buf.indexOf(needle, i + 1)) yield i;
}

// 1. Где в бинарнике лежит запись имени файла
const needle = Buffer.from(fileName, 'utf16le').swap16();
const anchors = [...findAll(needle)].map(i => i - 6).filter(p => readName(p) === fileName);
if (!anchors.length) { console.error(`"${fileName}" не найден`); process.exit(2); }

// 2. Обход дерева ресурсов от предполагаемого корня (запись 22 байта в Qt6, 14 в старом формате)
function parseTree(base, size) {
    const files = [], dirs = [];
    const walk = (idx, parent, depth) => {
        const p = base + idx * size;
        if (depth > 64 || p + size > buf.length || files.length + dirs.length > 100000) throw 0;
        const e = { nameOff: u32(p), flags: u16(p + 4), parent };
        if (e.flags === 2) {                       // каталог: count, firstChild
            const count = u32(p + 6), first = u32(p + 10);
            if (count > 10000 || !first) throw 0;
            dirs.push(e);
            for (let c = 0; c < count; c++) walk(first + c, e, depth + 1);
        } else if ([0, 1, 4].includes(e.flags)) {  // файл: dataOff
            e.dataOff = u32(p + 10);
            files.push(e);
        } else throw 0;
    };
    try { walk(0, null, 0); return { files, dirs: dirs.slice(1) }; } catch { return null; }
}

// 3. Начало таблицы данных: блоки [u32 размер][байты] идут подряд
function findDataStart(files) {
    const offs = [...new Set(files.map(f => f.dataOff))].sort((a, b) => a - b);
    if (offs.length < 2) return -1;
    const sig = Buffer.alloc(4);
    sig.writeUInt32BE(offs[1] - offs[0] - 4);
    for (const i of findAll(sig)) {
        const start = i - offs[0];
        if (start >= 0 && offs.every((o, k) => start + o + 4 <= buf.length &&
            (k + 1 === offs.length || o + 4 + u32(start + o) === offs[k + 1]))) return start;
    }
    return -1;
}

const fullPath = e => (e.parent && e.parent.parent ? fullPath(e.parent) + '/' : '') + e.name;

for (const root of findAll(Buffer.from([0, 0, 0, 0, 0, 2]))) {      // корень: nameOff=0, flags=2
    if (root + 14 > buf.length || u32(root + 10) !== 1) continue;    // firstChild = 1
    for (const size of [22, 14]) {
        const tree = parseTree(root, size);
        if (!tree) continue;
        const nodes = [...tree.files, ...tree.dirs];
        for (const anchor of anchors) {
            for (const f of tree.files) {
                // Предположение: f — наш файл; тогда все имена дерева должны читаться корректно
                const namesStart = anchor - f.nameOff;
                if (!nodes.every(n => (n.name = readName(namesStart + n.nameOff)) !== null)) continue;
                const target = tree.files.find(x => x.name === fileName && ('/' + fullPath(x)).endsWith('/' + wanted));
                if (!target) continue;
                const dataStart = findDataStart(tree.files);
                if (dataStart < 0) continue;
                // 4. Чтение и распаковка: flags 1 = zlib (с u32 исходного размера впереди), 4 = zstd
                const p = dataStart + target.dataOff;
                const raw = buf.subarray(p + 4, p + 4 + u32(p));
                const data = target.flags === 1 ? zlib.inflateSync(raw.subarray(4))
                           : target.flags === 4 ? zlib.zstdDecompressSync(raw) : raw;
                const out = outFile || fileName;
                fs.writeFileSync(out, data);
                console.log(`:/${fullPath(target)} -> ${out} (${data.length} байт)`);
                process.exit(0);
            }
        }
    }
}
console.error(`Файл "${wanted}" не удалось извлечь`);
process.exit(3);
