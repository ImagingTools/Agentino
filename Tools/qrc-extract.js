#!/usr/bin/env node
// Извлечение файлов из ресурсов Qt (rcc), вкомпилированных в exe/dll, без запуска бинарника.
//
//   node qrc-extract.js <binary> <fileName> [outDir] [--list] [--all]
//
//   <fileName>  имя файла в ресурсах (например AgentinoMain.qml) — служит якорем для поиска дерева ресурсов
//   outDir      куда сохранять (по умолчанию ./qrc-out)
//   --list      только вывести список файлов найденного дерева ресурсов
//   --all       извлечь всё дерево, а не только <fileName>
//
// Формат (qtbase/src/corelib/io/qresource.cpp, rcc):
//   names:  [u16 BE длина][u32 BE qt_hash][UTF-16BE символы]
//   struct: запись 14 байт (v1) или 22 байта (v2+, + u64 lastModified)
//           каталог: nameOff u32, flags u16 (=2), childCount u32, firstChild u32
//           файл:    nameOff u32, flags u16 (1=zlib, 4=zstd), territory u16, language u16, dataOff u32
//   data:   [u32 BE размер][байты]; zlib-блок начинается с u32 BE исходного размера

const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const args = process.argv.slice(2);
const flags = new Set(args.filter(a => a.startsWith('--')));
const [binPath, fileName, outDir = 'qrc-out'] = args.filter(a => !a.startsWith('--'));
if (!binPath || !fileName) {
    console.error('usage: node qrc-extract.js <binary> <fileName> [outDir] [--list] [--all]');
    process.exit(1);
}

const buf = fs.readFileSync(binPath);
const u16 = p => buf.readUInt16BE(p);
const u32 = p => buf.readUInt32BE(p);

function qtHash(str) {
    let h = 0;
    for (let i = 0; i < str.length; i++) {
        h = ((h << 4) + str.charCodeAt(i)) >>> 0;
        h = (h ^ ((h & 0xf0000000) >>> 23)) >>> 0;
        h = (h & 0x0fffffff) >>> 0;
    }
    return h;
}

function readName(p) {
    if (p < 0 || p + 6 > buf.length) return null;
    const len = u16(p);
    if (len === 0 || len > 1024 || p + 6 + len * 2 > buf.length) return null;
    let s = '';
    for (let i = 0; i < len; i++) s += String.fromCharCode(u16(p + 6 + i * 2));
    return qtHash(s) === u32(p + 2) ? s : null;
}

function utf16be(str) {
    const b = Buffer.alloc(str.length * 2);
    for (let i = 0; i < str.length; i++) b.writeUInt16BE(str.charCodeAt(i), i * 2);
    return b;
}

// 1. Позиции записи имени-якоря в таблице имён
const anchorPositions = [];
const needle = utf16be(fileName);
for (let i = buf.indexOf(needle); i >= 0; i = buf.indexOf(needle, i + 1)) {
    if (readName(i - 6) === fileName) anchorPositions.push(i - 6);
}
if (!anchorPositions.length) {
    console.error(`Имя "${fileName}" не найдено в таблицах имён ресурсов.`);
    process.exit(2);
}

// 2. Кандидаты на корень дерева: nameOff=0, flags=2, count, firstChild=1
function parseTree(structPos, entrySize) {
    const entries = [];
    const maxEntries = 100000;
    const walk = (index, parentPath, depth) => {
        if (depth > 64 || entries.length > maxEntries) throw 0;
        const p = structPos + index * entrySize;
        if (p + entrySize > buf.length) throw 0;
        const nameOff = u32(p), fl = u16(p + 4);
        const e = { index, nameOff, flags: fl, parentPath };
        entries.push(e);
        if (fl === 2) {
            const count = u32(p + 6), first = u32(p + 10);
            if (count > 10000 || first === 0 || first > maxEntries) throw 0;
            e.children = [];
            for (let c = 0; c < count; c++) e.children.push(walk(first + c, e, depth + 1));
        } else if (fl === 0 || fl === 1 || fl === 4) {
            e.dataOff = u32(p + 10);
        } else throw 0;
        return e;
    };
    try { return walk(0, null, 0) && entries; } catch { return null; }
}

const rootSig = Buffer.from([0, 0, 0, 0, 0, 2]);
const trees = [];
for (let i = buf.indexOf(rootSig); i >= 0; i = buf.indexOf(rootSig, i + 1)) {
    if (i + 14 > buf.length || u32(i + 10) !== 1 || u32(i + 6) === 0) continue;
    for (const entrySize of [22, 14]) {
        const entries = parseTree(i, entrySize);
        if (!entries || entries.length < 2) continue;
        // 3. Привязка к таблице имён: какая запись — наш якорь?
        for (const anchor of anchorPositions) {
            for (const e of entries.slice(1)) {
                const namesStart = anchor - e.nameOff;
                if (entries.slice(1).every(x => (x.name = readName(namesStart + x.nameOff)) !== null)) {
                    trees.push({ structPos: i, entrySize, namesStart, entries });
                    break;
                }
            }
            if (trees.length && trees[trees.length - 1].entries === entries) break;
        }
    }
}
if (!trees.length) {
    console.error('Дерево ресурсов, содержащее якорь, не найдено.');
    process.exit(3);
}

const fullPath = e => (e.parentPath && e.parentPath.parentPath ? fullPath(e.parentPath) : '') + '/' + e.name;

// 4. Поиск начала таблицы данных: цепочка [size][bytes] должна совпасть со смещениями файлов
function findDataStart(files) {
    const offs = [...new Set(files.map(f => f.dataOff))].sort((a, b) => a - b);
    const check = start => {
        for (let k = 0; k < offs.length; k++) {
            const p = start + offs[k];
            if (p + 4 > buf.length) return false;
            const size = u32(p);
            if (p + 4 + size > buf.length) return false;
            if (k + 1 < offs.length && offs[k] + 4 + size !== offs[k + 1]) return false;
        }
        return true;
    };
    if (offs.length >= 2) {
        const sig = Buffer.alloc(4);
        sig.writeUInt32BE(offs[1] - offs[0] - 4);
        for (let i = buf.indexOf(sig); i >= 0; i = buf.indexOf(sig, i + 1)) {
            const start = i - offs[0];
            if (start >= 0 && check(start)) return start;
        }
    }
    return -1;
}

function decode(e, dataStart) {
    const p = dataStart + e.dataOff;
    const raw = buf.subarray(p + 4, p + 4 + u32(p));
    if (e.flags === 1) return zlib.inflateSync(raw.subarray(4));
    if (e.flags === 4) return zlib.zstdDecompressSync(raw);
    return raw;
}

const seen = new Set();
let extracted = 0, resolved = 0;
for (const t of trees) {
    const key = `${t.structPos}`;
    if (seen.has(key)) continue;
    seen.add(key);
    const files = t.entries.filter(e => e.flags !== 2);
    const dataStart = findDataStart(files);
    if (dataStart < 0) continue; // ложное совпадение (или дерево из одного файла)
    resolved++;
    console.log(`Дерево ресурсов: struct @0x${t.structPos.toString(16)}, names @0x${t.namesStart.toString(16)}, ` +
        `data @${dataStart >= 0 ? '0x' + dataStart.toString(16) : '?'}, записей ${t.entrySize} байт, файлов ${files.length}`);
    if (flags.has('--list')) {
        for (const f of files) console.log(`  :${fullPath(f)}  [${['raw', 'zlib', '', '', 'zstd'][f.flags]}]`);
        continue;
    }
    for (const f of files) {
        if (!flags.has('--all') && f.name !== fileName) continue;
        const rel = fullPath(f);
        const out = path.join(outDir, rel);
        fs.mkdirSync(path.dirname(out), { recursive: true });
        fs.writeFileSync(out, decode(f, dataStart));
        console.log(`  :${rel} -> ${out}`);
        extracted++;
    }
}
if (!resolved) {
    console.error('Найдено имя, но не удалось восстановить дерево ресурсов с таблицей данных.');
    process.exit(4);
}
if (!flags.has('--list')) console.log(`Извлечено файлов: ${extracted}`);
