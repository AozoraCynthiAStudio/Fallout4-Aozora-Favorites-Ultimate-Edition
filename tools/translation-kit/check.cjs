'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { crc32 } = require('node:zlib');

function read(file) {
  const bytes = fs.readFileSync(file);
  const encoding = bytes[0] === 255 && bytes[1] === 254 ? 'utf-16le' : 'utf-8';
  const text = new TextDecoder(encoding, {fatal:true}).decode(bytes);
  const rows = new Map();
  for (const [i,line] of text.split(/\r?\n/).entries()) {
    if (!line) continue;
    const [key,value,...extra] = line.split('\t');
    if (!/^\$AOZORA_[A-Z_0-9]+$/.test(key) || !value?.trim() || extra.length ||
        /[\x00-\x1f\uFFFD]/.test(value)) throw Error('Invalid key, text or tab on line ' + (i+1));
    if (rows.has(key)) throw Error('Duplicate ' + key);
    if (Buffer.byteLength(value) > 1023) throw Error('Text too long for HUD reader ' + key);
    rows.set(key,value);
  }
  return rows;
}

// Small, uncompressed ZIP with ASCII entry names and no external dependencies.
function archive(names, data) {
  const local=[], directory=[];
  let offset=0;
  for (const name of names) {
    const file=Buffer.from('Interface/Translations/AozoraFavorites_'+name+'.txt');
    const header=Buffer.alloc(30);
    header.writeUInt32LE(0x04034b50);
    header.writeUInt16LE(20,4);
    header.writeUInt16LE(33,12);
    header.writeUInt32LE(crc32(data),14);
    header.writeUInt32LE(data.length,18);
    header.writeUInt32LE(data.length,22);
    header.writeUInt16LE(file.length,26);
    const entry=Buffer.alloc(46);
    entry.writeUInt32LE(0x02014b50);
    entry.writeUInt16LE(20,4);
    header.copy(entry,6,4);
    entry.writeUInt32LE(offset,42);
    directory.push(entry,file);
    local.push(header,file,data);
    offset+=header.length+file.length+data.length;
  }
  const central=Buffer.concat(directory), end=Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50);
  end.writeUInt16LE(names.length,8);
  end.writeUInt16LE(names.length,10);
  end.writeUInt32LE(central.length,12);
  end.writeUInt32LE(offset,16);
  return Buffer.concat([...local,central,end]);
}

try {
  const [lang,input,output] = process.argv.slice(2);
  if (!/^[a-z]{2,4}$/.test(lang || '') || !input || (output && !/\.zip$/i.test(output)))
    throw Error('Usage: node check.cjs en translated.txt [patch.zip]');
  const base=read(path.join(__dirname,'AozoraFavorites_en.txt')), rows=read(input);
  const errors=[];
  for (const k of base.keys()) if (!rows.has(k)) errors.push('Missing '+k);
  for (const k of rows.keys()) if (!base.has(k)) errors.push('Unknown '+k);
  if (errors.length) throw Error(errors.join('\n'));
  console.log('OK: '+base.size+' keys');
  if (output) {
    if (!crc32) throw Error('ZIP output requires Node.js 22.2 or later.');
    const data=Buffer.from('\ufeff'+Array.from(base.keys(),k=>k+'\t'+rows.get(k)+'\r\n').join(''),'utf16le');
    const names=lang==='en'?['en']:['en',lang];
    fs.writeFileSync(output,archive(names,data),{flag:'wx'});
    console.log('Created '+output+' ('+names.join(', ')+')');
  }
} catch(e) { console.error(e.message); process.exitCode=1; }
