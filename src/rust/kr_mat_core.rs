// KR Material Studio v2.0.0 - Native Rust Core Library (Zero external crates)
// Compiles cleanly with: rustc --edition 2021 -O --crate-type cdylib -D warnings src/rust/kr_mat_core.rs -o KR_BUILD/kr_mat_core.dll

use std::collections::{BTreeMap, BTreeSet, HashMap};
use std::ffi::{CStr, CString};
use std::fs::{self, File};
use std::io::{BufReader, Read, Seek, SeekFrom, Write};
use std::os::raw::c_char;
use std::panic::catch_unwind;
use std::path::{Component, Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

pub const KR_MAT_ABI_VERSION: i32 = 2;
pub const KR_OK: i32 = 0;
pub const KR_ERR_INVALID: i32 = 1;
pub const KR_ERR_IO: i32 = 2;
pub const KR_ERR_PARSE: i32 = 3;
pub const KR_ERR_NOT_FOUND: i32 = 4;
pub const KR_ERR_AMBIGUOUS: i32 = 5;
pub const KR_ERR_SECURITY: i32 = 6;
pub const KR_ERR_INTERNAL: i32 = 7;

const MAX_ZIP_ENTRY_BYTES: u64 = 256 * 1024 * 1024;
const MAX_FBX_DEPTH: usize = 64;

// ---------------- SHA-256 (FIPS 180-4) ----------------
const K256: [u32; 64] = [
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2,
];

struct Sha256 {
    h: [u32; 8],
    buf: [u8; 64],
    buf_len: usize,
    total: u64,
}

impl Sha256 {
    fn new() -> Self {
        Self {
            h: [0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19],
            buf: [0; 64],
            buf_len: 0,
            total: 0,
        }
    }
    fn compress(h: &mut [u32; 8], block: &[u8; 64]) {
        let mut w = [0u32; 64];
        for i in 0..16 {
            w[i] = u32::from_be_bytes([block[i*4], block[i*4+1], block[i*4+2], block[i*4+3]]);
        }
        for i in 16..64 {
            let s0 = w[i-15].rotate_right(7) ^ w[i-15].rotate_right(18) ^ (w[i-15] >> 3);
            let s1 = w[i-2].rotate_right(17) ^ w[i-2].rotate_right(19) ^ (w[i-2] >> 10);
            w[i] = w[i-16].wrapping_add(s0).wrapping_add(w[i-7]).wrapping_add(s1);
        }
        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut hh] = *h;
        for i in 0..64 {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let t1 = hh.wrapping_add(s1).wrapping_add(ch).wrapping_add(K256[i]).wrapping_add(w[i]);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let t2 = s0.wrapping_add(maj);
            hh = g; g = f; f = e; e = d.wrapping_add(t1);
            d = c; c = b; b = a; a = t1.wrapping_add(t2);
        }
        h[0] = h[0].wrapping_add(a); h[1] = h[1].wrapping_add(b);
        h[2] = h[2].wrapping_add(c); h[3] = h[3].wrapping_add(d);
        h[4] = h[4].wrapping_add(e); h[5] = h[5].wrapping_add(f);
        h[6] = h[6].wrapping_add(g); h[7] = h[7].wrapping_add(hh);
    }
    fn update(&mut self, mut data: &[u8]) {
        self.total = self.total.wrapping_add(data.len() as u64);
        while !data.is_empty() {
            let take = (64 - self.buf_len).min(data.len());
            self.buf[self.buf_len..self.buf_len + take].copy_from_slice(&data[..take]);
            self.buf_len += take;
            data = &data[take..];
            if self.buf_len == 64 {
                Self::compress(&mut self.h, &self.buf);
                self.buf_len = 0;
            }
        }
    }
    fn finish(mut self) -> String {
        let bits = self.total.wrapping_mul(8);
        self.buf[self.buf_len] = 0x80;
        self.buf_len += 1;
        if self.buf_len > 56 {
            for b in &mut self.buf[self.buf_len..64] { *b = 0; }
            Self::compress(&mut self.h, &self.buf);
            self.buf_len = 0;
        }
        for b in &mut self.buf[self.buf_len..56] { *b = 0; }
        self.buf[56..64].copy_from_slice(&bits.to_be_bytes());
        Self::compress(&mut self.h, &self.buf);
        let mut out = String::with_capacity(64);
        for v in self.h {
            out.push_str(&format!("{:08x}", v));
        }
        out
    }
}

fn sha256_bytes(data: &[u8]) -> String {
    let mut s = Sha256::new();
    s.update(data);
    s.finish()
}

fn sha256_file(path: &Path) -> Result<String, String> {
    let f = File::open(path).map_err(|e| format!("open {}: {}", path.display(), e))?;
    let mut r = BufReader::with_capacity(65536, f);
    let mut s = Sha256::new();
    let mut buf = [0u8; 65536];
    loop {
        let n = r.read(&mut buf).map_err(|e| e.to_string())?;
        if n == 0 { break; }
        s.update(&buf[..n]);
    }
    Ok(s.finish())
}

// ---------------- CRC-32 (ISO 3309) ----------------
fn crc32_update(mut crc: u32, data: &[u8]) -> u32 {
    crc = !crc;
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            if (crc & 1) != 0 { crc = (crc >> 1) ^ 0xedb88320; } else { crc >>= 1; }
        }
    }
    !crc
}

// ---------------- RFC 1951 Inflate (bounds-checked) ----------------
struct BitReader<'a> {
    data: &'a [u8],
    pos: usize,
    bit_buf: u64,
    bit_cnt: u32,
}
impl<'a> BitReader<'a> {
    fn new(data: &'a [u8]) -> Self { Self { data, pos: 0, bit_buf: 0, bit_cnt: 0 } }
    fn fill(&mut self, n: u32) {
        while self.bit_cnt < n && self.pos < self.data.len() {
            self.bit_buf |= (self.data[self.pos] as u64) << self.bit_cnt;
            self.pos += 1;
            self.bit_cnt += 8;
        }
    }
    fn read(&mut self, n: u32) -> Result<u32, String> {
        if n == 0 { return Ok(0); }
        self.fill(n);
        if self.bit_cnt < n { return Err("unexpected EOF in deflate stream".into()); }
        let v = (self.bit_buf & ((1u64 << n) - 1)) as u32;
        self.bit_buf >>= n;
        self.bit_cnt -= n;
        Ok(v)
    }
    fn align_byte(&mut self) {
        let drop = self.bit_cnt % 8;
        self.bit_buf >>= drop;
        self.bit_cnt -= drop;
    }
    fn read_bytes(&mut self, len: usize) -> Result<Vec<u8>, String> {
        self.align_byte();
        let mut out = Vec::with_capacity(len.min(1024 * 1024));
        for _ in 0..len {
            if self.bit_cnt >= 8 {
                out.push((self.bit_buf & 0xff) as u8);
                self.bit_buf >>= 8;
                self.bit_cnt -= 8;
            } else if self.pos < self.data.len() {
                out.push(self.data[self.pos]);
                self.pos += 1;
            } else {
                return Err("unexpected EOF in stored deflate block".into());
            }
        }
        Ok(out)
    }
}

struct Huff {
    counts: [u16; 16],
    symbols: Vec<u16>,
}
impl Huff {
    fn from_lengths(lengths: &[u8]) -> Result<Self, String> {
        let mut counts = [0u16; 16];
        for &l in lengths {
            if l > 15 { return Err("invalid huffman code length".into()); }
            counts[l as usize] += 1;
        }
        counts[0] = 0;
        let mut offsets = [0usize; 16];
        let mut total = 0usize;
        for bits in 1..=15 {
            offsets[bits] = total;
            total += counts[bits] as usize;
        }
        let mut symbols = vec![0u16; total];
        for (sym, &l) in lengths.iter().enumerate() {
            if l != 0 {
                symbols[offsets[l as usize]] = sym as u16;
                offsets[l as usize] += 1;
            }
        }
        Ok(Self { counts, symbols })
    }
    fn decode(&self, br: &mut BitReader<'_>) -> Result<u16, String> {
        let mut code = 0u32;
        let mut first = 0u32;
        let mut index = 0usize;
        for len in 1..=15 {
            let bit = br.read(1)?;
            code |= bit;
            let count = self.counts[len] as u32;
            if code < first + count {
                let idx = index + (code - first) as usize;
                return self.symbols.get(idx).copied().ok_or_else(|| "huffman index OOB".into());
            }
            index += count as usize;
            first = (first + count) << 1;
            code <<= 1;
        }
        Err("invalid huffman code".into())
    }
}

fn inflate_raw(data: &[u8], max_out: usize) -> Result<Vec<u8>, String> {
    const LEN_BASE: [u16; 29] = [3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258];
    const LEN_EXT:  [u8; 29]  = [0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0];
    const DST_BASE: [u16; 30] = [1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577];
    const DST_EXT:  [u8; 30]  = [0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13];
    const CL_ORDER: [usize; 19] = [16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15];

    let mut br = BitReader::new(data);
    let mut out = Vec::new();
    loop {
        let bfinal = br.read(1)?;
        let btype = br.read(2)?;
        if btype == 0 {
            let hdr = br.read_bytes(4)?;
            let len = u16::from_le_bytes([hdr[0], hdr[1]]) as usize;
            let nlen = u16::from_le_bytes([hdr[2], hdr[3]]) as usize;
            if (len ^ 0xffff) != nlen { return Err("stored block len mismatch".into()); }
            if out.len().saturating_add(len) > max_out { return Err("decompression limit exceeded".into()); }
            let chunk = br.read_bytes(len)?;
            out.extend_from_slice(&chunk);
        } else if btype == 1 || btype == 2 {
            let (lit_h, dst_h) = if btype == 1 {
                let mut ll = [0u8; 288];
                for i in 0..=143 { ll[i] = 8; }
                for i in 144..=255 { ll[i] = 9; }
                for i in 256..=279 { ll[i] = 7; }
                for i in 280..=287 { ll[i] = 8; }
                let dl = [5u8; 32];
                (Huff::from_lengths(&ll)?, Huff::from_lengths(&dl)?)
            } else {
                let hlit = br.read(5)? as usize + 257;
                let hdist = br.read(5)? as usize + 1;
                let hclen = br.read(4)? as usize + 4;
                let mut cl = [0u8; 19];
                for i in 0..hclen { cl[CL_ORDER[i]] = br.read(3)? as u8; }
                let clh = Huff::from_lengths(&cl)?;
                let mut lens = Vec::with_capacity(hlit + hdist);
                while lens.len() < hlit + hdist {
                    let sym = clh.decode(&mut br)? as usize;
                    if sym < 16 {
                        lens.push(sym as u8);
                    } else if sym == 16 {
                        let rep = br.read(2)? as usize + 3;
                        let prev = *lens.last().ok_or_else(|| "repeat with empty lens".to_string())?;
                        for _ in 0..rep { lens.push(prev); }
                    } else if sym == 17 {
                        let rep = br.read(3)? as usize + 3;
                        for _ in 0..rep { lens.push(0); }
                    } else {
                        let rep = br.read(7)? as usize + 11;
                        for _ in 0..rep { lens.push(0); }
                    }
                }
                if lens.len() < hlit + hdist { return Err("short code lengths".into()); }
                (Huff::from_lengths(&lens[..hlit])?, Huff::from_lengths(&lens[hlit..hlit+hdist])?)
            };
            loop {
                let sym = lit_h.decode(&mut br)? as usize;
                if sym < 256 {
                    if out.len() + 1 > max_out { return Err("decompression limit exceeded".into()); }
                    out.push(sym as u8);
                } else if sym == 256 {
                    break;
                } else {
                    let li = sym - 257;
                    if li >= LEN_BASE.len() { return Err("invalid length symbol".into()); }
                    let l = LEN_BASE[li] as usize + br.read(LEN_EXT[li] as u32)? as usize;
                    let di = dst_h.decode(&mut br)? as usize;
                    if di >= DST_BASE.len() { return Err("invalid distance symbol".into()); }
                    let d = DST_BASE[di] as usize + br.read(DST_EXT[di] as u32)? as usize;
                    if d == 0 || d > out.len() { return Err("invalid backreference".into()); }
                    if out.len().saturating_add(l) > max_out { return Err("decompression limit exceeded".into()); }
                    for _ in 0..l {
                        let b = out[out.len() - d];
                        out.push(b);
                    }
                }
            }
        } else {
            return Err("reserved deflate block type".into());
        }
        if bfinal != 0 { break; }
    }
    Ok(out)
}

#[allow(dead_code)]
fn inflate_zlib(data: &[u8], max_out: usize) -> Result<Vec<u8>, String> {
    if data.len() < 6 { return Err("zlib stream too short".into()); }
    if (data[0] & 0x0f) != 8 { return Err("unsupported zlib compression method".into()); }
    inflate_raw(&data[2..data.len()-4], max_out)
}

// ---------------- Minimal JSON Escaping & Parser ----------------
fn jesc(s: &str) -> String {
    let mut o = String::with_capacity(s.len() + 2);
    o.push('"');
    for c in s.chars() {
        match c {
            '"' => o.push_str("\\\""),
            '\\' => o.push_str("\\\\"),
            '\n' => o.push_str("\\n"),
            '\r' => o.push_str("\\r"),
            '\t' => o.push_str("\\t"),
            c if (c as u32) < 0x20 => o.push_str(&format!("\\u{:04x}", c as u32)),
            _ => o.push(c),
        }
    }
    o.push('"');
    o
}

#[derive(Clone, Debug)]
enum Json {
    Null,
    Bool(bool),
    Num(f64),
    Str(String),
    Arr(Vec<Json>),
    Obj(BTreeMap<String, Json>),
}

impl Json {
    fn as_str(&self) -> Option<&str> { if let Json::Str(s) = self { Some(s) } else { None } }
    fn as_u64(&self) -> Option<u64> { if let Json::Num(n) = self { Some((*n).max(0.0) as u64) } else { None } }
    fn as_bool(&self) -> Option<bool> { if let Json::Bool(b) = self { Some(*b) } else { None } }
    fn as_arr(&self) -> Option<&[Json]> { if let Json::Arr(a) = self { Some(a) } else { None } }
    fn as_obj(&self) -> Option<&BTreeMap<String, Json>> { if let Json::Obj(o) = self { Some(o) } else { None } }
    fn to_json(&self) -> String {
        match self {
            Json::Null => "null".into(),
            Json::Bool(b) => if *b { "true" } else { "false" }.into(),
            Json::Num(n) => {
                if n.is_finite() {
                    if n.fract() == 0.0 && n.abs() < 9e15 { format!("{:.0}", n) } else { format!("{}", n) }
                } else { "0".into() }
            }
            Json::Str(s) => jesc(s),
            Json::Arr(a) => format!("[{}]", a.iter().map(|v| v.to_json()).collect::<Vec<_>>().join(",")),
            Json::Obj(o) => format!("{{{}}}", o.iter().map(|(k,v)| format!("{}:{}", jesc(k), v.to_json())).collect::<Vec<_>>().join(",")),
        }
    }
}

struct JParser<'a> { s: &'a [u8], i: usize }
impl<'a> JParser<'a> {
    fn ws(&mut self) { while self.i < self.s.len() && matches!(self.s[self.i], b' '|b'\n'|b'\r'|b'\t') { self.i += 1; } }
    fn parse(&mut self) -> Result<Json, String> {
        self.ws();
        if self.i >= self.s.len() { return Err("unexpected EOF".into()); }
        match self.s[self.i] {
            b'"' => self.str().map(Json::Str),
            b'{' => self.obj(),
            b'[' => self.arr(),
            b't' => { self.expect(b"true")?; Ok(Json::Bool(true)) }
            b'f' => { self.expect(b"false")?; Ok(Json::Bool(false)) }
            b'n' => { self.expect(b"null")?; Ok(Json::Null) }
            b'-' | b'0'..=b'9' => self.num(),
            c => Err(format!("unexpected char {}", c as char)),
        }
    }
    fn expect(&mut self, tok: &[u8]) -> Result<(), String> {
        if self.s[self.i..].starts_with(tok) { self.i += tok.len(); Ok(()) } else { Err("bad token".into()) }
    }
    fn str(&mut self) -> Result<String, String> {
        self.i += 1;
        let mut out = String::new();
        while self.i < self.s.len() {
            let b = self.s[self.i]; self.i += 1;
            if b == b'"' { return Ok(out); }
            if b == b'\\' {
                if self.i >= self.s.len() { return Err("bad escape".into()); }
                let e = self.s[self.i]; self.i += 1;
                match e {
                    b'"' => out.push('"'),
                    b'\\' => out.push('\\'),
                    b'/' => out.push('/'),
                    b'n' => out.push('\n'),
                    b'r' => out.push('\r'),
                    b't' => out.push('\t'),
                    b'b' => out.push('\x08'),
                    b'f' => out.push('\x0c'),
                    b'u' => {
                        if self.i + 4 > self.s.len() { return Err("bad unicode escape".into()); }
                        let hex = std::str::from_utf8(&self.s[self.i..self.i+4]).map_err(|e| e.to_string())?;
                        let cp = u32::from_str_radix(hex, 16).map_err(|e| e.to_string())?;
                        self.i += 4;
                        if let Some(ch) = char::from_u32(cp) { out.push(ch); }
                    }
                    _ => return Err("unknown escape".into()),
                }
            } else if b < 0x80 {
                out.push(b as char);
            } else {
                let start = self.i - 1;
                let width = if (b & 0xe0) == 0xc0 { 2 } else if (b & 0xf0) == 0xe0 { 3 } else { 4 };
                if start + width > self.s.len() { return Err("bad utf8".into()); }
                let ch_s = std::str::from_utf8(&self.s[start..start+width]).map_err(|e| e.to_string())?;
                out.push_str(ch_s);
                self.i = start + width;
            }
        }
        Err("unterminated string".into())
    }
    fn num(&mut self) -> Result<Json, String> {
        let start = self.i;
        while self.i < self.s.len() && matches!(self.s[self.i], b'-'|b'+'|b'.'|b'e'|b'E'|b'0'..=b'9') { self.i += 1; }
        let s = std::str::from_utf8(&self.s[start..self.i]).map_err(|e| e.to_string())?;
        let n = s.parse::<f64>().map_err(|e| e.to_string())?;
        Ok(Json::Num(n))
    }
    fn arr(&mut self) -> Result<Json, String> {
        self.i += 1;
        let mut a = Vec::new();
        loop {
            self.ws();
            if self.i < self.s.len() && self.s[self.i] == b']' { self.i += 1; return Ok(Json::Arr(a)); }
            a.push(self.parse()?);
            self.ws();
            if self.i < self.s.len() && self.s[self.i] == b',' { self.i += 1; continue; }
            if self.i < self.s.len() && self.s[self.i] == b']' { self.i += 1; return Ok(Json::Arr(a)); }
            return Err("expected , or ]".into());
        }
    }
    fn obj(&mut self) -> Result<Json, String> {
        self.i += 1;
        let mut m = BTreeMap::new();
        loop {
            self.ws();
            if self.i < self.s.len() && self.s[self.i] == b'}' { self.i += 1; return Ok(Json::Obj(m)); }
            if self.i >= self.s.len() || self.s[self.i] != b'"' { return Err("expected key".into()); }
            let k = self.str()?;
            self.ws();
            if self.i >= self.s.len() || self.s[self.i] != b':' { return Err("expected :".into()); }
            self.i += 1;
            let v = self.parse()?;
            m.insert(k, v);
            self.ws();
            if self.i < self.s.len() && self.s[self.i] == b',' { self.i += 1; continue; }
            if self.i < self.s.len() && self.s[self.i] == b'}' { self.i += 1; return Ok(Json::Obj(m)); }
            return Err("expected , or }".into());
        }
    }
}

fn parse_json(s: &str) -> Result<Json, String> {
    JParser { s: s.as_bytes(), i: 0 }.parse()
}

// ---------------- Image Header Reader (No full pixel decode) ----------------
fn read_image_dims(path: &Path) -> (u32, u32, &'static str) {
    let ext = path.extension().and_then(|e| e.to_str()).unwrap_or("").to_ascii_lowercase();
    let mut f = match File::open(path) { Ok(v) => v, Err(_) => return (0, 0, "unknown") };
    let mut buf = vec![0u8; 65536];
    let n = f.read(&mut buf).unwrap_or(0);
    let b = &buf[..n];
    // PNG
    if b.len() >= 24 && &b[0..8] == b"\x89PNG\r\n\x1a\n" {
        let w = u32::from_be_bytes([b[16], b[17], b[18], b[19]]);
        let h = u32::from_be_bytes([b[20], b[21], b[22], b[23]]);
        return (w, h, "PNG");
    }
    // JPEG SOF scan
    if b.len() >= 4 && b[0] == 0xff && b[1] == 0xd8 {
        let mut i = 2;
        while i + 9 < b.len() {
            if b[i] != 0xff { i += 1; continue; }
            let m = b[i + 1];
            i += 2;
            if m == 0xd8 || m == 0xd9 { continue; }
            if i + 2 > b.len() { break; }
            let seg_len = u16::from_be_bytes([b[i], b[i + 1]]) as usize;
            if matches!(m, 0xc0 | 0xc1 | 0xc2 | 0xc3) && i + 7 <= b.len() {
                let h = u16::from_be_bytes([b[i + 3], b[i + 4]]) as u32;
                let w = u16::from_be_bytes([b[i + 5], b[i + 6]]) as u32;
                return (w, h, "JPEG");
            }
            if seg_len < 2 { break; }
            i = i.saturating_add(seg_len);
        }
        return (0, 0, "JPEG");
    }
    // BMP
    if b.len() >= 26 && &b[0..2] == b"BM" {
        let w = i32::from_le_bytes([b[18], b[19], b[20], b[21]]).unsigned_abs();
        let h = i32::from_le_bytes([b[22], b[23], b[24], b[25]]).unsigned_abs();
        return (w, h, "BMP");
    }
    // DDS
    if b.len() >= 20 && &b[0..4] == b"DDS " {
        let h = u32::from_le_bytes([b[12], b[13], b[14], b[15]]);
        let w = u32::from_le_bytes([b[16], b[17], b[18], b[19]]);
        return (w, h, "DDS");
    }
    // TGA
    if ext == "tga" && b.len() >= 18 {
        let w = u16::from_le_bytes([b[12], b[13]]) as u32;
        let h = u16::from_le_bytes([b[14], b[15]]) as u32;
        return (w, h, "TGA");
    }
    // HDR Radiance
    if b.starts_with(b"#?RADIANCE") || b.starts_with(b"#?RGBE") {
        if let Ok(txt) = std::str::from_utf8(&b[..b.len().min(2048)]) {
            for line in txt.lines() {
                if let Some(rest) = line.strip_prefix("-Y ") {
                    let parts: Vec<&str> = rest.split_whitespace().collect();
                    if parts.len() >= 3 && parts[1] == "+X" {
                        let h = parts[0].parse().unwrap_or(0);
                        let w = parts[2].parse().unwrap_or(0);
                        return (w, h, "HDR");
                    }
                }
            }
        }
        return (0, 0, "HDR");
    }
    if b.len() >= 4 && &b[0..4] == b"\x76\x2f\x31\x01" { return (0, 0, "EXR"); }
    if b.len() >= 4 && (&b[0..4] == b"II\x2a\x00" || &b[0..4] == b"MM\x00\x2a") { return (0, 0, "TIFF"); }
    if b.len() >= 12 && &b[0..4] == b"RIFF" && &b[8..12] == b"WEBP" { return (0, 0, "WEBP"); }
    (0, 0, "unknown")
}

fn is_supported_tex_ext(path: &Path) -> bool {
    matches!(
        path.extension().and_then(|e| e.to_str()).unwrap_or("").to_ascii_lowercase().as_str(),
        "png" | "jpg" | "jpeg" | "tif" | "tiff" | "tga" | "bmp" | "dds" | "exr" | "hdr" | "webp"
    )
}

fn classify_channel(filename: &str) -> Option<&'static str> {
    let s = filename.to_ascii_lowercase();
    let is_bb = s.contains("billboard");
    if is_bb {
        if s.contains("basecolor") || s.contains("albedo") { return Some("Billboard_BaseColor"); }
        if s.contains("normal") { return Some("Billboard_Normal"); }
        if s.contains("opacity") || s.contains("alpha") { return Some("Billboard_Opacity"); }
        if s.contains("translucen") { return Some("Billboard_Translucency"); }
        return None;
    }
    if s.contains("normal_directx") || s.contains("normaldx") || s.contains("nor_dx") || s.contains("_dx.") { return Some("Normal_DirectX"); }
    if s.contains("normal_opengl") || s.contains("normalgl") || s.contains("nor_gl") || s.contains("normal") || s.contains("_nrm") { return Some("Normal_OpenGL"); }
    if s.contains("roughness") || s.contains("_rough") || s.starts_with("rough") { return Some("Roughness"); }
    if s.contains("glossiness") || s.contains("gloss") { return Some("Glossiness"); }
    if s.contains("metallic") || s.contains("metalness") || s.contains("_metal") { return Some("Metallic"); }
    if s.contains("ambientocclusion") || s.contains("ambient_occlusion") || s.contains("_ao.") || s.contains("_ao_") || s.starts_with("ao.") || s.starts_with("ao_") { return Some("AmbientOcclusion"); }
    if s.contains("displacement") || s.contains("_disp") { return Some("Displacement"); }
    if s.contains("height") || s.contains("_bump") || s.starts_with("bump") { return Some("Height"); }
    if s.contains("opacity") || s.contains("alpha") || s.contains("_mask") { return Some("Alpha"); }
    if s.contains("emissive") || s.contains("emission") { return Some("Emission"); }
    if s.contains("translucen") || s.contains("subsurface") || s.contains("_sss") { return Some("Subsurface"); }
    if s.contains("transmission") { return Some("Transmission"); }
    if s.contains("_orm.") || s.contains("_arm.") || s.contains("_rma.") { return Some("ORM"); }
    if s.contains("basecolor") || s.contains("base_color") { return Some("BaseColor"); }
    if s.contains("albedo") { return Some("Albedo"); }
    if s.contains("diffuse") { return Some("Diffuse"); }
    if s.contains("_color") || s.contains("_col.") || s.starts_with("color") { return Some("BaseColor"); }
    if s.contains("cavity") { return Some("Cavity"); }
    if s.contains("specular") { return Some("Specular"); }
    None
}

fn suggest_category(folder_name: &str, channels: &BTreeMap<String, Json>) -> (&'static str, &'static str, Vec<&'static str>) {
    let f = folder_name.to_ascii_lowercase();
    if f == "forest_leaf_litter" {
        return ("Waldboden", "suggested", vec!["wald", "laub", "boden", "forest", "litter", "herbst"]);
    }
    if f.contains("feather") {
        let mut tags = vec!["gefieder", "feder", "vogel", "feather", "bird"];
        if f.contains("raven") { tags.push("rabe"); tags.push("schwarz"); }
        if f.contains("eagle") { tags.push("adler"); tags.push("braun"); }
        if f.contains("grey") { tags.push("grau"); tags.push("hell"); }
        return ("Gefieder", "suggested", tags);
    }
    if f.contains("leaf_") || f.contains("leaves") {
        let mut tags = vec!["blatt", "blätter", "baum", "leaf", "foliage"];
        if f.contains("beech") { tags.push("buche"); tags.push("grün"); }
        if f.contains("birch") { tags.push("birke"); tags.push("grün"); }
        if f.contains("autumn") { tags.push("herbst"); tags.push("braun"); tags.push("orange"); }
        return ("Blätter", "suggested", tags);
    }
    if f.contains("bark") { return ("Baumrinde", "suggested", vec!["rinde", "baum", "holz", "bark", "dunkel"]); }
    if f.contains("grass") { return ("Gras", "suggested", vec!["gras", "wiese", "grün", "grass", "natur"]); }
    if f.contains("moss") { return ("Moos", "suggested", vec!["moos", "grün", "wald", "moss"]); }
    if f.contains("rock") || f.contains("cliff") { return ("Fels", "suggested", vec!["fels", "stein", "gebirge", "rock", "grau"]); }
    if f.contains("soil") || f.contains("dirt") { return ("Erde", "suggested", vec!["erde", "boden", "braun", "soil"]); }
    if f.contains("forest_ground") || f.contains("ground") { return ("Waldboden", "suggested", vec!["wald", "boden", "ground", "natur"]); }
    if channels.contains_key("Billboard_Opacity") || channels.contains_key("Alpha") {
        if channels.contains_key("Billboard_BaseColor") {
            return ("Baumkronen", "suggested", vec!["baum", "krone", "laub", "vegetation", "alpha", "transparent"]);
        }
    }
    ("Unbekannt", "unclassified", vec!["pbr", "4k", "scan"])
}

fn stable_id(folder_name: &str) -> String {
    folder_name.chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '_' || c == '-' { c.to_ascii_lowercase() } else { '_' })
        .collect()
}

fn now_unix() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0)
}

fn is_safe_rel_path(p: &str) -> bool {
    if p.is_empty() || p.contains('\0') || p.starts_with('/') || p.starts_with('\\') || p.contains(':') {
        return false;
    }
    for comp in Path::new(p).components() {
        if matches!(comp, Component::ParentDir | Component::RootDir | Component::Prefix(_)) {
            return false;
        }
    }
    true
}

fn atomic_write(path: &Path, content: &str) -> Result<(), String> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent).map_err(|e| format!("mkdir {}: {}", parent.display(), e))?;
    }
    let tmp = path.with_extension("json.tmp");
    {
        let mut f = File::create(&tmp).map_err(|e| format!("create tmp: {}", e))?;
        f.write_all(content.as_bytes()).map_err(|e| format!("write tmp: {}", e))?;
        f.sync_all().ok();
    }
    if path.exists() { let _ = fs::remove_file(path); }
    fs::rename(&tmp, path).map_err(|e| format!("rename tmp: {}", e))
}

fn load_db_json(db_path: &Path) -> Result<Vec<BTreeMap<String, Json>>, String> {
    if !db_path.exists() { return Ok(Vec::new()); }
    let txt = fs::read_to_string(db_path).map_err(|e| e.to_string())?;
    let root = parse_json(&txt)?;
    let arr = root.as_obj()
        .and_then(|o| o.get("materials"))
        .and_then(|v| v.as_arr())
        .ok_or_else(|| "invalid db format".to_string())?;
    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        if let Some(o) = item.as_obj() { out.push(o.clone()); }
    }
    Ok(out)
}

fn save_db_json(db_path: &Path, materials_dir: &str, mats: &[BTreeMap<String, Json>], synthetic: bool) -> Result<(), String> {
    let mut root = BTreeMap::new();
    root.insert("schema_version".into(), Json::Num(2.0));
    root.insert("updated_at".into(), Json::Num(now_unix() as f64));
    root.insert("materials_dir".into(), Json::Str(materials_dir.into()));
    root.insert("synthetic".into(), Json::Bool(synthetic));
    root.insert("count".into(), Json::Num(mats.len() as f64));
    let arr = mats.iter().map(|m| Json::Obj(m.clone())).collect();
    root.insert("materials".into(), Json::Arr(arr));
    atomic_write(db_path, &Json::Obj(root).to_json())
}

fn collect_files_recursive(dir: &Path, out: &mut Vec<PathBuf>) {
    if let Ok(rd) = fs::read_dir(dir) {
        let mut entries: Vec<_> = rd.filter_map(|e| e.ok()).collect();
        entries.sort_by_key(|e| e.file_name());
        for e in entries {
            let p = e.path();
            if p.is_dir() { collect_files_recursive(&p, out); }
            else if p.is_file() && is_supported_tex_ext(&p) { out.push(p); }
        }
    }
}

fn scan_library_impl(materials_dir: &Path, db_path: &Path) -> Result<String, String> {
    if !materials_dir.is_dir() {
        return Err(format!("materials dir not found: {}", materials_dir.display()));
    }
    // Load existing metadata to preserve custom display_name, category, tags, favorite, license, origin
    let existing_list = load_db_json(db_path).unwrap_or_default();
    let mut existing: HashMap<String, BTreeMap<String, Json>> = HashMap::new();
    for m in existing_list {
        if let Some(id) = m.get("id").and_then(|v| v.as_str()) {
            existing.insert(id.to_string(), m);
        }
    }

    let mut folders: Vec<PathBuf> = fs::read_dir(materials_dir)
        .map_err(|e| e.to_string())?
        .filter_map(|e| e.ok())
        .map(|e| e.path())
        .filter(|p| p.is_dir())
        .collect();
    folders.sort();

    let mut result = Vec::with_capacity(folders.len());
    let mut total_files = 0u64;
    let mut total_bytes = 0u64;

    for folder in folders {
        let fname = folder.file_name().and_then(|n| n.to_str()).unwrap_or("").to_string();
        if fname.is_empty() { continue; }
        let id = stable_id(&fname);
        let mut files = Vec::new();
        collect_files_recursive(&folder, &mut files);
        if files.is_empty() { continue; }

        let mut channels = BTreeMap::new();
        let mut max_w = 0u32;
        let mut max_h = 0u32;
        let mut mat_bytes = 0u64;
        let mut has_alpha = false;
        let mut missing_channels = Vec::new();

        for fp in &files {
            let f_name = fp.file_name().and_then(|n| n.to_str()).unwrap_or("");
            let meta = fs::metadata(fp).ok();
            let fsize = meta.as_ref().map(|m| m.len()).unwrap_or(0);
            let mtime = meta.and_then(|m| m.modified().ok())
                .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
                .map(|d| d.as_secs()).unwrap_or(0);
            mat_bytes += fsize;
            total_bytes += fsize;
            total_files += 1;

            let Some(ch) = classify_channel(f_name) else { continue; };
            let (w, h, fmt) = read_image_dims(fp);
            max_w = max_w.max(w);
            max_h = max_h.max(h);
            if ch == "Alpha" || ch == "Billboard_Opacity" { has_alpha = true; }

            let rel = fp.strip_prefix(&folder).unwrap_or(fp)
                .to_string_lossy().replace('\\', "/");
            let colorspace = if matches!(ch, "BaseColor"|"Albedo"|"Diffuse"|"Emission"|"Billboard_BaseColor") { "sRGB" } else { "Non-Color" };

            let mut cobj = BTreeMap::new();
            cobj.insert("file".into(), Json::Str(rel));
            cobj.insert("width".into(), Json::Num(w as f64));
            cobj.insert("height".into(), Json::Num(h as f64));
            cobj.insert("format".into(), Json::Str(fmt.into()));
            cobj.insert("bytes".into(), Json::Num(fsize as f64));
            cobj.insert("mtime".into(), Json::Num(mtime as f64));
            cobj.insert("colorspace".into(), Json::Str(colorspace.into()));
            // Reuse sha256 if file size & mtime match previous DB entry
            let prev_sha = existing.get(&id)
                .and_then(|em| em.get("channels"))
                .and_then(|cs| cs.as_obj())
                .and_then(|co| co.get(ch))
                .and_then(|cv| cv.as_obj())
                .and_then(|c| {
                    let pm = c.get("mtime").and_then(|v| v.as_u64()).unwrap_or(0);
                    let pb = c.get("bytes").and_then(|v| v.as_u64()).unwrap_or(0);
                    if pm == mtime && pb == fsize {
                        c.get("sha256").and_then(|v| v.as_str()).map(|s| s.to_string())
                    } else { None }
                });
            let sha = prev_sha.unwrap_or_else(|| sha256_file(fp).unwrap_or_default());
            cobj.insert("sha256".into(), Json::Str(sha));
            channels.insert(ch.to_string(), Json::Obj(cobj));
        }

        let has_color = channels.contains_key("BaseColor") || channels.contains_key("Albedo") || channels.contains_key("Diffuse");
        let has_norm = channels.contains_key("Normal_OpenGL") || channels.contains_key("Normal_DirectX");
        let has_rough = channels.contains_key("Roughness") || channels.contains_key("Glossiness");
        if !has_color { missing_channels.push(Json::Str("BaseColor".into())); }
        if !has_norm { missing_channels.push(Json::Str("Normal_OpenGL".into())); }
        if !has_rough { missing_channels.push(Json::Str("Roughness".into())); }
        let validation = if missing_channels.is_empty() { "valid" } else { "incomplete" };

        let (def_cat, def_cstat, def_tags) = suggest_category(&fname, &channels);
        let prev = existing.get(&id);

        let display_name = prev.and_then(|p| p.get("display_name")).and_then(|v| v.as_str())
            .unwrap_or(&fname).to_string();
        let category = prev.and_then(|p| p.get("category")).and_then(|v| v.as_str())
            .unwrap_or(def_cat).to_string();
        let cstatus = prev.and_then(|p| p.get("classification_status")).and_then(|v| v.as_str())
            .unwrap_or(def_cstat).to_string();
        let favorite = prev.and_then(|p| p.get("favorite")).and_then(|v| v.as_bool()).unwrap_or(false);
        let license = prev.and_then(|p| p.get("license")).and_then(|v| v.as_str()).unwrap_or("unknown").to_string();
        let origin = prev.and_then(|p| p.get("origin")).and_then(|v| v.as_str()).unwrap_or("local").to_string();
        let tags: Vec<Json> = if let Some(pt) = prev.and_then(|p| p.get("tags")).and_then(|v| v.as_arr()) {
            pt.to_vec()
        } else {
            def_tags.into_iter().map(|t| Json::Str(t.into())).collect()
        };

        let mut obj = BTreeMap::new();
        obj.insert("id".into(), Json::Str(id));
        obj.insert("folder".into(), Json::Str(fname.clone()));
        obj.insert("display_name".into(), Json::Str(display_name));
        obj.insert("rel_path".into(), Json::Str(format!("Materials/{}", fname)));
        obj.insert("category".into(), Json::Str(category));
        obj.insert("classification_status".into(), Json::Str(cstatus));
        obj.insert("tags".into(), Json::Arr(tags));
        obj.insert("favorite".into(), Json::Bool(favorite));
        obj.insert("license".into(), Json::Str(license));
        obj.insert("origin".into(), Json::Str(origin));
        obj.insert("max_width".into(), Json::Num(max_w as f64));
        obj.insert("max_height".into(), Json::Num(max_h as f64));
        obj.insert("bytes".into(), Json::Num(mat_bytes as f64));
        obj.insert("channel_count".into(), Json::Num(channels.len() as f64));
        obj.insert("has_alpha".into(), Json::Bool(has_alpha));
        obj.insert("validation".into(), Json::Str(validation.into()));
        obj.insert("missing_channels".into(), Json::Arr(missing_channels));
        obj.insert("channels".into(), Json::Obj(channels));
        result.push(obj);
    }

    save_db_json(db_path, &materials_dir.to_string_lossy(), &result, false)?;
    let mut summary = BTreeMap::new();
    summary.insert("ok".into(), Json::Bool(true));
    summary.insert("materials".into(), Json::Num(result.len() as f64));
    summary.insert("files".into(), Json::Num(total_files as f64));
    summary.insert("total_bytes".into(), Json::Num(total_bytes as f64));
    summary.insert("db_path".into(), Json::Str(db_path.to_string_lossy().into()));
    Ok(Json::Obj(summary).to_json())
}

// ---------------- Semantic Local Search ----------------
fn expand_terms(query: &str) -> Vec<String> {
    let mut out = Vec::new();
    let lower = query.to_ascii_lowercase();
    for raw in lower.split(|c: char| !c.is_alphanumeric() && c != 'ä' && c != 'ö' && c != 'ü' && c != 'ß') {
        if raw.is_empty() { continue; }
        out.push(raw.to_string());
        let syns: &[&str] = match raw {
            "naturstein" | "stein" | "mauerwerk" | "fels" | "felsig" => &["rock", "stone", "cliff", "fels", "naturstein"],
            "baumrinde" | "rinde" | "holz" => &["bark", "wood", "rinde", "baum"],
            "baumblätter" | "blätter" | "blatt" | "laub" => &["leaf", "leaves", "blatt", "blätter", "billboard"],
            "gras" | "wiese" => &["grass", "gras", "meadow"],
            "gebirge" | "gebirgsboden" => &["rock", "mountain", "ground", "fels"],
            "rabe" | "rabengefieder" | "schwarz" => &["raven", "feather", "rabe", "schwarz"],
            "adler" | "braun" => &["eagle", "feather", "brown", "braun"],
            "gefieder" | "feder" => &["feather", "gefieder", "feder"],
            "erde" | "boden" | "waldboden" => &["soil", "ground", "forest", "boden", "erde"],
            "normalmap" | "normal" => &["normal", "normal_opengl", "normal_directx"],
            "transparent" | "alpha" => &["alpha", "opacity", "billboard_opacity"],
            "2k" => &["2048"],
            "4k" => &["4096"],
            _ => &[],
        };
        for s in syns { out.push((*s).to_string()); }
    }
    out
}

fn search_impl(db_path: &Path, query: &str, filters_json: &str) -> Result<String, String> {
    let mats = load_db_json(db_path)?;
    let filters = if filters_json.trim().is_empty() {
        BTreeMap::new()
    } else {
        parse_json(filters_json).ok().and_then(|j| j.as_obj().cloned()).unwrap_or_default()
    };
    let f_cat = filters.get("category").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
    let f_ch = filters.get("channel").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
    let f_min_res = filters.get("resolution").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
    let f_alpha = filters.get("alpha").and_then(|v| v.as_bool()).unwrap_or(false);
    let f_fav = filters.get("favorite").and_then(|v| v.as_bool()).unwrap_or(false);

    let terms = expand_terms(query);
    let mut hits = Vec::new();
    for m in &mats {
        if !f_cat.is_empty() {
            let mc = m.get("category").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
            if !mc.contains(&f_cat) { continue; }
        }
        if f_fav && !m.get("favorite").and_then(|v| v.as_bool()).unwrap_or(false) { continue; }
        if f_alpha && !m.get("has_alpha").and_then(|v| v.as_bool()).unwrap_or(false) { continue; }
        if f_min_res > 0 {
            let w = m.get("max_width").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
            let h = m.get("max_height").and_then(|v| v.as_u64()).unwrap_or(0) as u32;
            if w < f_min_res && h < f_min_res { continue; }
        }
        if !f_ch.is_empty() {
            let has = m.get("channels").and_then(|v| v.as_obj())
                .map(|cs| cs.keys().any(|k| k.to_ascii_lowercase().contains(&f_ch)))
                .unwrap_or(false);
            if !has { continue; }
        }
        if !terms.is_empty() {
            let mut hay = String::new();
            for k in ["id", "folder", "display_name", "category"] {
                if let Some(s) = m.get(k).and_then(|v| v.as_str()) {
                    hay.push(' ');
                    hay.push_str(&s.to_ascii_lowercase());
                }
            }
            if let Some(ts) = m.get("tags").and_then(|v| v.as_arr()) {
                for t in ts { if let Some(s) = t.as_str() { hay.push(' '); hay.push_str(&s.to_ascii_lowercase()); } }
            }
            if let Some(cs) = m.get("channels").and_then(|v| v.as_obj()) {
                for k in cs.keys() { hay.push(' '); hay.push_str(&k.to_ascii_lowercase()); }
            }
            let mw = m.get("max_width").and_then(|v| v.as_u64()).unwrap_or(0);
            hay.push_str(&format!(" {}", mw));
            let score = terms.iter().filter(|t| hay.contains(t.as_str())).count();
            if score == 0 { continue; }
        }
        hits.push(Json::Obj(m.clone()));
    }
    let mut out = BTreeMap::new();
    out.insert("ok".into(), Json::Bool(true));
    out.insert("query".into(), Json::Str(query.into()));
    out.insert("count".into(), Json::Num(hits.len() as f64));
    out.insert("total".into(), Json::Num(mats.len() as f64));
    out.insert("materials".into(), Json::Arr(hits));
    Ok(Json::Obj(out).to_json())
}

fn find_material_index(mats: &[BTreeMap<String, Json>], id_or_name: &str) -> Result<usize, (i32, String)> {
    let q = id_or_name.to_ascii_lowercase();
    for (i, m) in mats.iter().enumerate() {
        let id = m.get("id").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
        let fld = m.get("folder").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
        if id == q || fld == q { return Ok(i); }
    }
    let mut matches = Vec::new();
    for (i, m) in mats.iter().enumerate() {
        let dn = m.get("display_name").and_then(|v| v.as_str()).unwrap_or("").to_ascii_lowercase();
        if dn == q { return Ok(i); }
        if dn.contains(&q) { matches.push(i); }
    }
    if matches.len() == 1 { return Ok(matches[0]); }
    if matches.len() > 1 {
        let names: Vec<_> = matches.iter().filter_map(|&i| mats[i].get("id").and_then(|v| v.as_str())).collect();
        return Err((KR_ERR_AMBIGUOUS, format!("ambiguous material '{}': {:?}", id_or_name, names)));
    }
    Err((KR_ERR_NOT_FOUND, format!("material not found: {}", id_or_name)))
}

// ---------------- Native ZIP / ZIP64 Streaming Reader & Exporter ----------------
struct ZipEntry {
    name: String,
    method: u16,
    crc: u32,
    comp_size: u64,
    uncomp_size: u64,
    local_offset: u64,
}

fn read_u16_le(b: &[u8], off: usize) -> Result<u16, String> {
    if off + 2 > b.len() { return Err("ZIP OOB u16".into()); }
    Ok(u16::from_le_bytes([b[off], b[off+1]]))
}
fn read_u32_le(b: &[u8], off: usize) -> Result<u32, String> {
    if off + 4 > b.len() { return Err("ZIP OOB u32".into()); }
    Ok(u32::from_le_bytes([b[off], b[off+1], b[off+2], b[off+3]]))
}
fn read_u64_le(b: &[u8], off: usize) -> Result<u64, String> {
    if off + 8 > b.len() { return Err("ZIP OOB u64".into()); }
    Ok(u64::from_le_bytes([b[off],b[off+1],b[off+2],b[off+3],b[off+4],b[off+5],b[off+6],b[off+7]]))
}

fn zip_list_entries(zip_path: &Path) -> Result<(File, Vec<ZipEntry>), String> {
    let mut f = File::open(zip_path).map_err(|e| e.to_string())?;
    let fsize = f.metadata().map_err(|e| e.to_string())?.len();
    if fsize < 22 { return Err("file too small for ZIP".into()); }
    let tail_len = fsize.min(65557) as usize;
    f.seek(SeekFrom::Start(fsize - tail_len as u64)).map_err(|e| e.to_string())?;
    let mut tail = vec![0u8; tail_len];
    f.read_exact(&mut tail).map_err(|e| e.to_string())?;
    let mut eocd = None;
    for i in (0..=tail_len.saturating_sub(22)).rev() {
        if read_u32_le(&tail, i)? == 0x06054b50 {
            eocd = Some(i);
            break;
        }
    }
    let e = eocd.ok_or_else(|| "ZIP EOCD not found".to_string())?;
    let mut total_entries = read_u16_le(&tail, e + 10)? as u64;
    let mut cd_size = read_u32_le(&tail, e + 12)? as u64;
    let mut cd_offset = read_u32_le(&tail, e + 16)? as u64;

    // ZIP64 locator check
    if (total_entries == 0xffff || cd_size == 0xffffffff || cd_offset == 0xffffffff) && e >= 20 {
        if read_u32_le(&tail, e - 20)? == 0x07064b50 {
            let z64_off = read_u64_le(&tail, e - 12)?;
            f.seek(SeekFrom::Start(z64_off)).map_err(|e| e.to_string())?;
            let mut z64 = [0u8; 56];
            f.read_exact(&mut z64).map_err(|e| e.to_string())?;
            if read_u32_le(&z64, 0)? == 0x06064b50 {
                total_entries = read_u64_le(&z64, 32)?;
                cd_size = read_u64_le(&z64, 40)?;
                cd_offset = read_u64_le(&z64, 48)?;
            }
        }
    }
    if cd_offset.saturating_add(cd_size) > fsize || cd_size > 64 * 1024 * 1024 {
        return Err("invalid ZIP central directory bounds".into());
    }
    f.seek(SeekFrom::Start(cd_offset)).map_err(|e| e.to_string())?;
    let mut cd = vec![0u8; cd_size as usize];
    f.read_exact(&mut cd).map_err(|e| e.to_string())?;

    let mut off = 0usize;
    let mut entries = Vec::new();
    for _ in 0..total_entries {
        if off + 46 > cd.len() { break; }
        if read_u32_le(&cd, off)? != 0x02014b50 { return Err("bad ZIP central entry".into()); }
        let method = read_u16_le(&cd, off + 10)?;
        let crc = read_u32_le(&cd, off + 16)?;
        let mut comp_size = read_u32_le(&cd, off + 20)? as u64;
        let mut uncomp_size = read_u32_le(&cd, off + 24)? as u64;
        let nlen = read_u16_le(&cd, off + 28)? as usize;
        let xlen = read_u16_le(&cd, off + 30)? as usize;
        let clen = read_u16_le(&cd, off + 32)? as usize;
        let mut local_offset = read_u32_le(&cd, off + 42)? as u64;
        if off + 46 + nlen + xlen + clen > cd.len() { return Err("truncated ZIP entry".into()); }
        let name = String::from_utf8_lossy(&cd[off+46..off+46+nlen]).to_string();
        let extra = &cd[off+46+nlen..off+46+nlen+xlen];
        let mut xo = 0;
        while xo + 4 <= extra.len() {
            let tag = read_u16_le(extra, xo)?;
            let sz = read_u16_le(extra, xo + 2)? as usize;
            xo += 4;
            if tag == 0x0001 && xo + sz <= extra.len() {
                let mut zo = xo;
                if uncomp_size == 0xffffffff && zo + 8 <= xo + sz { uncomp_size = read_u64_le(extra, zo)?; zo += 8; }
                if comp_size == 0xffffffff && zo + 8 <= xo + sz { comp_size = read_u64_le(extra, zo)?; zo += 8; }
                if local_offset == 0xffffffff && zo + 8 <= xo + sz { local_offset = read_u64_le(extra, zo)?; }
            }
            xo += sz;
        }
        off += 46 + nlen + xlen + clen;
        if !name.ends_with('/') {
            entries.push(ZipEntry { name, method, crc, comp_size, uncomp_size, local_offset });
        }
    }
    Ok((f, entries))
}

fn zip_extract_entry(f: &mut File, e: &ZipEntry) -> Result<Vec<u8>, String> {
    if !is_safe_rel_path(&e.name) { return Err(format!("unsafe zip path: {}", e.name)); }
    if e.uncomp_size > MAX_ZIP_ENTRY_BYTES || e.comp_size > MAX_ZIP_ENTRY_BYTES {
        return Err(format!("zip entry exceeds size limit: {}", e.name));
    }
    f.seek(SeekFrom::Start(e.local_offset)).map_err(|err| err.to_string())?;
    let mut lh = [0u8; 30];
    f.read_exact(&mut lh).map_err(|err| err.to_string())?;
    if read_u32_le(&lh, 0)? != 0x04034b50 { return Err("bad local zip header".into()); }
    let nlen = read_u16_le(&lh, 26)? as u64;
    let xlen = read_u16_le(&lh, 28)? as u64;
    f.seek(SeekFrom::Start(e.local_offset + 30 + nlen + xlen)).map_err(|err| err.to_string())?;
    let mut comp = vec![0u8; e.comp_size as usize];
    f.read_exact(&mut comp).map_err(|err| err.to_string())?;
    let raw = match e.method {
        0 => comp,
        8 => inflate_raw(&comp, MAX_ZIP_ENTRY_BYTES as usize)?,
        m => return Err(format!("unsupported zip method {}", m)),
    };
    if crc32_update(0, &raw) != e.crc {
        return Err(format!("CRC mismatch in {}", e.name));
    }
    Ok(raw)
}

fn zip_write_store(out_path: &Path, items: &[(String, PathBuf)]) -> Result<u64, String> {
    if let Some(p) = out_path.parent() { fs::create_dir_all(p).map_err(|e| e.to_string())?; }
    let mut out = File::create(out_path).map_err(|e| e.to_string())?;
    let mut cd = Vec::new();
    let mut offset = 0u64;
    for (arc_name, src_path) in items {
        let data = fs::read(src_path).map_err(|e| e.to_string())?;
        let crc = crc32_update(0, &data);
        let sz = data.len() as u32;
        let nb = arc_name.as_bytes();
        // Local header
        out.write_all(&0x04034b50u32.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&20u16.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?; // store
        out.write_all(&0u32.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&crc.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&sz.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&sz.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&(nb.len() as u16).to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?;
        out.write_all(nb).map_err(|e| e.to_string())?;
        out.write_all(&data).map_err(|e| e.to_string())?;
        // Central header
        cd.extend_from_slice(&0x02014b50u32.to_le_bytes());
        cd.extend_from_slice(&20u16.to_le_bytes());
        cd.extend_from_slice(&20u16.to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u32.to_le_bytes());
        cd.extend_from_slice(&crc.to_le_bytes());
        cd.extend_from_slice(&sz.to_le_bytes());
        cd.extend_from_slice(&sz.to_le_bytes());
        cd.extend_from_slice(&(nb.len() as u16).to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u16.to_le_bytes());
        cd.extend_from_slice(&0u32.to_le_bytes());
        cd.extend_from_slice(&(offset as u32).to_le_bytes());
        cd.extend_from_slice(nb);
        offset += 30 + nb.len() as u64 + sz as u64;
    }
    let cd_off = offset as u32;
    let cd_len = cd.len() as u32;
    out.write_all(&cd).map_err(|e| e.to_string())?;
    out.write_all(&0x06054b50u32.to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&(items.len() as u16).to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&(items.len() as u16).to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&cd_len.to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&cd_off.to_le_bytes()).map_err(|e| e.to_string())?;
    out.write_all(&0u16.to_le_bytes()).map_err(|e| e.to_string())?;
    Ok(offset + cd.len() as u64 + 22)
}

// ---------------- Native Streaming Binary FBX Parser ----------------
struct FbxVideo {
    id: i64,
    name: String,
    filename: String,
    rel_filename: String,
    content_offset: u64,
    content_len: u64,
    is_raw: bool,
}

fn detect_ext_magic(data: &[u8], fallback: &str) -> &'static str {
    if data.starts_with(b"\x89PNG\r\n\x1a\n") { return ".png"; }
    if data.starts_with(b"\xff\xd8\xff") { return ".jpg"; }
    if data.starts_with(b"DDS ") { return ".dds"; }
    if data.starts_with(b"BM") { return ".bmp"; }
    if data.starts_with(b"\x76\x2f\x31\x01") { return ".exr"; }
    if data.starts_with(b"#?RADIANCE") || data.starts_with(b"#?RGBE") { return ".hdr"; }
    if data.len() >= 12 && &data[0..4] == b"RIFF" && &data[8..12] == b"WEBP" { return ".webp"; }
    if data.len() >= 4 && (&data[0..4] == b"II\x2a\x00" || &data[0..4] == b"MM\x00\x2a") { return ".tif"; }
    match fallback.to_ascii_lowercase().as_str() {
        ".png" => ".png", ".jpg"|".jpeg" => ".jpg", ".tga" => ".tga", ".bmp" => ".bmp",
        ".dds" => ".dds", ".exr" => ".exr", ".hdr" => ".hdr", ".tif"|".tiff" => ".tif", ".webp" => ".webp",
        _ => ".bin",
    }
}

fn sanitize_stem(name: &str) -> String {
    let base = name.replace('\\', "/");
    let fname = base.rsplit('/').next().unwrap_or("texture");
    let stem = fname.rsplit_once('.').map(|x| x.0).unwrap_or(fname);
    let s: String = stem.chars().map(|c| {
        if matches!(c, '<'|'>'|':'|'"'|'/'|'\\'|'|'|'?'|'*') || (c as u32) < 0x20 { '_' } else { c }
    }).collect();
    let trimmed = s.trim_matches(|c| c == ' ' || c == '.');
    if trimmed.is_empty() { "texture".into() } else { trimmed.into() }
}

fn fbx_read_node_header(f: &mut File, fsize: u64, is64: bool) -> Result<Option<(u64, u64, u64, String)>, String> {
    let hdr_size = if is64 { 25u64 } else { 13u64 };
    let pos = f.stream_position().map_err(|e| e.to_string())?;
    if pos + hdr_size > fsize { return Ok(None); }
    let mut hdr = [0u8; 25];
    f.read_exact(&mut hdr[..hdr_size as usize]).map_err(|e| e.to_string())?;
    let (end_off, num_props, prop_len, name_len) = if is64 {
        (
            u64::from_le_bytes(hdr[0..8].try_into().unwrap()),
            u64::from_le_bytes(hdr[8..16].try_into().unwrap()),
            u64::from_le_bytes(hdr[16..24].try_into().unwrap()),
            hdr[24] as usize,
        )
    } else {
        (
            u32::from_le_bytes(hdr[0..4].try_into().unwrap()) as u64,
            u32::from_le_bytes(hdr[4..8].try_into().unwrap()) as u64,
            u32::from_le_bytes(hdr[8..12].try_into().unwrap()) as u64,
            hdr[12] as usize,
        )
    };
    if end_off == 0 { return Ok(None); }
    if end_off > fsize || end_off < pos + hdr_size + name_len as u64 {
        return Err(format!("invalid FBX node end_offset {} at {}", end_off, pos));
    }
    let mut nbuf = vec![0u8; name_len];
    if name_len > 0 { f.read_exact(&mut nbuf).map_err(|e| e.to_string())?; }
    let name = String::from_utf8_lossy(&nbuf).to_string();
    Ok(Some((end_off, num_props, prop_len, name)))
}

fn fbx_read_props_small(f: &mut File, num_props: u64, prop_len: u64) -> Result<Vec<(u8, String, i64, u64, u64)>, String> {
    let start = f.stream_position().map_err(|e| e.to_string())?;
    let limit = start.saturating_add(prop_len);
    let mut out = Vec::new();
    for _ in 0..num_props.min(64) {
        let cur = f.stream_position().map_err(|e| e.to_string())?;
        if cur >= limit { break; }
        let mut t = [0u8; 1];
        f.read_exact(&mut t).map_err(|e| e.to_string())?;
        match t[0] {
            b'S' | b'R' => {
                let mut lb = [0u8; 4];
                f.read_exact(&mut lb).map_err(|e| e.to_string())?;
                let len = u32::from_le_bytes(lb) as u64;
                let data_pos = f.stream_position().map_err(|e| e.to_string())?;
                if t[0] == b'S' && len <= 4096 {
                    let mut sb = vec![0u8; len as usize];
                    f.read_exact(&mut sb).map_err(|e| e.to_string())?;
                    out.push((b'S', String::from_utf8_lossy(&sb).to_string(), 0, data_pos, len));
                } else {
                    f.seek(SeekFrom::Start(data_pos.saturating_add(len))).map_err(|e| e.to_string())?;
                    out.push((t[0], String::new(), 0, data_pos, len));
                }
            }
            b'L' => {
                let mut b8 = [0u8; 8]; f.read_exact(&mut b8).map_err(|e| e.to_string())?;
                out.push((b'L', String::new(), i64::from_le_bytes(b8), cur + 1, 8));
            }
            b'I' => {
                let mut b4 = [0u8; 4]; f.read_exact(&mut b4).map_err(|e| e.to_string())?;
                out.push((b'I', String::new(), i32::from_le_bytes(b4) as i64, cur + 1, 4));
            }
            b'Y' => { f.seek(SeekFrom::Current(2)).map_err(|e| e.to_string())?; }
            b'C' => { f.seek(SeekFrom::Current(1)).map_err(|e| e.to_string())?; }
            b'F' => { f.seek(SeekFrom::Current(4)).map_err(|e| e.to_string())?; }
            b'D' => { f.seek(SeekFrom::Current(8)).map_err(|e| e.to_string())?; }
            b'f'|b'd'|b'l'|b'i'|b'b' => {
                let mut ab = [0u8; 12]; f.read_exact(&mut ab).map_err(|e| e.to_string())?;
                let comp_len = u32::from_le_bytes(ab[8..12].try_into().unwrap()) as u64;
                f.seek(SeekFrom::Current(comp_len as i64)).map_err(|e| e.to_string())?;
            }
            _ => break,
        }
    }
    f.seek(SeekFrom::Start(limit)).map_err(|e| e.to_string())?;
    Ok(out)
}

fn fbx_scan(fbx_path: &Path) -> Result<(u32, Vec<FbxVideo>, HashMap<i64, String>, HashMap<i64, String>, Vec<(i64, i64, String)>), String> {
    let mut f = File::open(fbx_path).map_err(|e| e.to_string())?;
    let fsize = f.metadata().map_err(|e| e.to_string())?.len();
    if fsize < 27 { return Err("file too small for binary FBX".into()); }
    let mut magic = [0u8; 27];
    f.read_exact(&mut magic).map_err(|e| e.to_string())?;
    if !magic.starts_with(b"Kaydara FBX Binary  \x00") {
        return Err("not a binary FBX file (use --backend blender for ASCII FBX)".into());
    }
    let version = u32::from_le_bytes(magic[23..27].try_into().unwrap());
    let is64 = version >= 7500;

    let mut videos = Vec::new();
    let mut materials: HashMap<i64, String> = HashMap::new();
    let mut textures: HashMap<i64, String> = HashMap::new();
    let mut conns: Vec<(i64, i64, String)> = Vec::new();

    fn walk(
        f: &mut File, fsize: u64, is64: bool, parent_end: u64, depth: usize,
        videos: &mut Vec<FbxVideo>,
        materials: &mut HashMap<i64, String>,
        textures: &mut HashMap<i64, String>,
        conns: &mut Vec<(i64, i64, String)>,
        cur_video: Option<usize>,
    ) -> Result<(), String> {
        if depth > MAX_FBX_DEPTH { return Err("FBX nesting depth exceeded".into()); }
        let sentinel = if is64 { 25u64 } else { 13u64 };
        while f.stream_position().map_err(|e| e.to_string())? + sentinel <= parent_end {
            let Some((end_off, nprops, plen, name)) = fbx_read_node_header(f, fsize, is64)? else { break; };
            if end_off > parent_end { return Err("FBX child exceeds parent bounds".into()); }
            let interesting = matches!(name.as_str(), "Objects"|"Video"|"Texture"|"Material"|"Connections"|"C"|"Content"|"Filename"|"RelativeFilename");
            if !interesting {
                // Skip geometry, animation, pose arrays completely without loading!
                f.seek(SeekFrom::Start(end_off)).map_err(|e| e.to_string())?;
                continue;
            }
            let props = fbx_read_props_small(f, nprops, plen)?;
            let mut next_vid = cur_video;
            match name.as_str() {
                "Video" => {
                    let id = props.first().map(|p| p.2).unwrap_or(0);
                    let vname = props.get(1).map(|p| p.1.clone()).unwrap_or_default();
                    videos.push(FbxVideo { id, name: vname, filename: String::new(), rel_filename: String::new(), content_offset: 0, content_len: 0, is_raw: false });
                    next_vid = Some(videos.len() - 1);
                }
                "Material" => {
                    if let (Some(p0), Some(p1)) = (props.first(), props.get(1)) {
                        materials.insert(p0.2, p1.1.split('\0').next().unwrap_or(&p1.1).to_string());
                    }
                }
                "Texture" => {
                    if let (Some(p0), Some(p1)) = (props.first(), props.get(1)) {
                        textures.insert(p0.2, p1.1.split('\0').next().unwrap_or(&p1.1).to_string());
                    }
                }
                "C" => {
                    if props.len() >= 3 {
                        let prop_name = props.get(3).map(|p| p.1.clone()).unwrap_or_default();
                        conns.push((props[1].2, props[2].2, prop_name));
                    }
                }
                "Filename" => {
                    if let (Some(vi), Some(p0)) = (cur_video, props.first()) {
                        if p0.0 == b'S' { videos[vi].filename = p0.1.clone(); }
                    }
                }
                "RelativeFilename" => {
                    if let (Some(vi), Some(p0)) = (cur_video, props.first()) {
                        if p0.0 == b'S' { videos[vi].rel_filename = p0.1.clone(); }
                    }
                }
                "Content" => {
                    if let (Some(vi), Some(p0)) = (cur_video, props.first()) {
                        if p0.0 == b'R' && p0.4 > 0 {
                            videos[vi].content_offset = p0.3;
                            videos[vi].content_len = p0.4;
                            videos[vi].is_raw = true;
                        }
                    }
                }
                _ => {}
            }
            if f.stream_position().map_err(|e| e.to_string())? + sentinel <= end_off && (name == "Objects" || name == "Video" || name == "Connections") {
                walk(f, fsize, is64, end_off, depth + 1, videos, materials, textures, conns, next_vid)?;
            }
            f.seek(SeekFrom::Start(end_off)).map_err(|e| e.to_string())?;
        }
        Ok(())
    }

    walk(&mut f, fsize, is64, fsize, 0, &mut videos, &mut materials, &mut textures, &mut conns, None)?;
    Ok((version, videos, materials, textures, conns))
}

fn fbx_inspect_impl(fbx_path: &Path) -> Result<String, String> {
    let (version, videos, materials, textures, conns) = fbx_scan(fbx_path)?;
    let embedded_count = videos.iter().filter(|v| v.content_len > 0).count();
    let external_count = videos.iter().filter(|v| v.content_len == 0).count();
    let mut vj = Vec::new();
    for v in &videos {
        let mut o = BTreeMap::new();
        o.insert("id".into(), Json::Num(v.id as f64));
        o.insert("name".into(), Json::Str(v.name.split('\0').next().unwrap_or(&v.name).into()));
        o.insert("filename".into(), Json::Str(v.filename.clone()));
        o.insert("embedded".into(), Json::Bool(v.content_len > 0));
        o.insert("bytes".into(), Json::Num(v.content_len as f64));
        vj.push(Json::Obj(o));
    }
    let mut root = BTreeMap::new();
    root.insert("ok".into(), Json::Bool(true));
    root.insert("source".into(), Json::Str(fbx_path.to_string_lossy().into()));
    root.insert("fbx_version".into(), Json::Num(version as f64));
    root.insert("embedded_textures".into(), Json::Num(embedded_count as f64));
    root.insert("external_references".into(), Json::Num(external_count as f64));
    root.insert("materials".into(), Json::Num(materials.len() as f64));
    root.insert("textures".into(), Json::Num(textures.len() as f64));
    root.insert("connections".into(), Json::Num(conns.len() as f64));
    root.insert("videos".into(), Json::Arr(vj));
    Ok(Json::Obj(root).to_json())
}

fn fbx_extract_impl(fbx_path: &Path, out_dir: &Path, embedded_only: bool) -> Result<String, String> {
    let (version, videos, materials, _textures, conns) = fbx_scan(fbx_path)?;
    fs::create_dir_all(out_dir).map_err(|e| e.to_string())?;
    let mut f = File::open(fbx_path).map_err(|e| e.to_string())?;
    let mut hashes: HashMap<String, String> = HashMap::new();
    let mut used_names: BTreeSet<String> = BTreeSet::new();
    let mut extracted = Vec::new();
    let mut missing = Vec::new();
    let mut unique = 0u64;

    // Build texture_id -> material_name map from Connections
    let mut tex_to_mat: HashMap<i64, String> = HashMap::new();
    let mut vid_to_tex: HashMap<i64, i64> = HashMap::new();
    for (src_id, dst_id, _prop) in &conns {
        if let Some(mname) = materials.get(dst_id) {
            tex_to_mat.insert(*src_id, mname.clone());
        }
        vid_to_tex.insert(*src_id, *dst_id);
    }

    for v in &videos {
        let data: Vec<u8> = if v.content_len > 0 {
            if v.content_len > MAX_ZIP_ENTRY_BYTES {
                missing.push(Json::Str(format!("too large: {}", v.name)));
                continue;
            }
            f.seek(SeekFrom::Start(v.content_offset)).map_err(|e| e.to_string())?;
            let mut buf = vec![0u8; v.content_len as usize];
            f.read_exact(&mut buf).map_err(|e| e.to_string())?;
            buf
        } else if !embedded_only {
            let p1 = PathBuf::from(&v.filename);
            let p2 = fbx_path.parent().unwrap_or(Path::new(".")).join(Path::new(&v.rel_filename).file_name().unwrap_or_default());
            let p3 = fbx_path.parent().unwrap_or(Path::new(".")).join(Path::new(&v.filename).file_name().unwrap_or_default());
            let found = [p1, p2, p3].into_iter().find(|p| p.is_file());
            if let Some(fp) = found {
                fs::read(&fp).map_err(|e| e.to_string())?
            } else {
                missing.push(Json::Str(v.filename.clone()));
                continue;
            }
        } else {
            missing.push(Json::Str(v.filename.clone()));
            continue;
        };

        let digest = sha256_bytes(&data);
        let out_name = if let Some(prev) = hashes.get(&digest) {
            prev.clone()
        } else {
            let orig_name = if !v.filename.is_empty() { &v.filename } else { &v.name };
            let stem = sanitize_stem(orig_name);
            let orig_ext = orig_name.rsplit_once('.').map(|x| format!(".{}", x.1)).unwrap_or_default();
            let ext = detect_ext_magic(&data, &orig_ext);
            let mut cand = format!("{}{}", stem, ext);
            let mut c_idx = 1u32;
            while used_names.contains(&cand) || out_dir.join(&cand).exists() {
                cand = format!("{}_{:03}{}", stem, c_idx, ext);
                c_idx += 1;
            }
            let dst = out_dir.join(&cand);
            fs::write(&dst, &data).map_err(|e| e.to_string())?;
            used_names.insert(cand.clone());
            hashes.insert(digest.clone(), cand.clone());
            unique += 1;
            cand
        };

        let mat_name = vid_to_tex.get(&v.id).and_then(|tid| tex_to_mat.get(tid)).cloned().unwrap_or_else(|| "unclassified".into());
        let (w, h, fmt) = read_image_dims(&out_dir.join(&out_name));
        let mut o = BTreeMap::new();
        o.insert("file".into(), Json::Str(out_name));
        o.insert("material".into(), Json::Str(mat_name));
        o.insert("width".into(), Json::Num(w as f64));
        o.insert("height".into(), Json::Num(h as f64));
        o.insert("format".into(), Json::Str(fmt.into()));
        o.insert("bytes".into(), Json::Num(data.len() as f64));
        o.insert("sha256".into(), Json::Str(digest));
        o.insert("embedded".into(), Json::Bool(v.content_len > 0));
        extracted.push(Json::Obj(o));
    }

    let mut report = BTreeMap::new();
    report.insert("ok".into(), Json::Bool(true));
    report.insert("backend".into(), Json::Str("native-rust".into()));
    report.insert("source".into(), Json::Str(fbx_path.to_string_lossy().into()));
    report.insert("fbx_version".into(), Json::Num(version as f64));
    report.insert("unique_textures".into(), Json::Num(unique as f64));
    report.insert("image_references".into(), Json::Num(extracted.len() as f64));
    report.insert("missing_count".into(), Json::Num(missing.len() as f64));
    report.insert("missing".into(), Json::Arr(missing));
    report.insert("textures".into(), Json::Arr(extracted));
    let json_str = Json::Obj(report).to_json();
    let _ = fs::write(out_dir.join("manifest.json"), &json_str);
    Ok(json_str)
}

// ---------------- C-ABI Helper Macros ----------------
fn c_to_str(ptr: *const c_char) -> Result<String, String> {
    if ptr.is_null() { return Err("null pointer".into()); }
    unsafe { CStr::from_ptr(ptr) }.to_str().map(|s| s.to_string()).map_err(|e| e.to_string())
}

fn write_out(out: *mut *mut c_char, s: String) {
    if out.is_null() { return; }
    let clean = s.replace('\0', "");
    if let Ok(cs) = CString::new(clean) {
        unsafe { *out = cs.into_raw(); }
    }
}

fn wrap_err(code: i32, msg: &str) -> String {
    format!("{{\"ok\":false,\"error_code\":{},\"error\":{}}}", code, jesc(msg))
}

#[no_mangle]
pub extern "C" fn kr_mat_abi_version() -> i32 { KR_MAT_ABI_VERSION }

#[no_mangle]
pub extern "C" fn kr_mat_free_string(ptr: *mut c_char) {
    if !ptr.is_null() {
        let _ = catch_unwind(|| unsafe { drop(CString::from_raw(ptr)); });
    }
}

#[no_mangle]
pub extern "C" fn kr_mat_scan_library(materials_dir: *const c_char, db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(md), Ok(dp)) = (c_to_str(materials_dir), c_to_str(db_path)) else {
            write_out(out_json, wrap_err(KR_ERR_INVALID, "invalid args")); return KR_ERR_INVALID;
        };
        match scan_library_impl(Path::new(&md), Path::new(&dp)) {
            Ok(j) => { write_out(out_json, j); KR_OK }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_IO, &e)); KR_ERR_IO }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_load_db(db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(db_path) else { return KR_ERR_INVALID; };
        match fs::read_to_string(&dp) {
            Ok(j) => { write_out(out_json, j); KR_OK }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_IO, &e.to_string())); KR_ERR_IO }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_search(db_path: *const c_char, query: *const c_char, filters_json: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(db_path) else { return KR_ERR_INVALID; };
        let q = c_to_str(query).unwrap_or_default();
        let f = c_to_str(filters_json).unwrap_or_default();
        match search_impl(Path::new(&dp), &q, &f) {
            Ok(j) => { write_out(out_json, j); KR_OK }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_IO, &e)); KR_ERR_IO }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_inspect(db_path: *const c_char, id_or_name: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(dp), Ok(q)) = (c_to_str(db_path), c_to_str(id_or_name)) else { return KR_ERR_INVALID; };
        let Ok(mats) = load_db_json(Path::new(&dp)) else {
            write_out(out_json, wrap_err(KR_ERR_IO, "cannot load db")); return KR_ERR_IO;
        };
        match find_material_index(&mats, &q) {
            Ok(i) => { write_out(out_json, Json::Obj(mats[i].clone()).to_json()); KR_OK }
            Err((code, msg)) => { write_out(out_json, wrap_err(code, &msg)); code }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_validate(db_path: *const c_char, id_or_name: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(dp), Ok(q)) = (c_to_str(db_path), c_to_str(id_or_name)) else { return KR_ERR_INVALID; };
        let Ok(mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let idx = match find_material_index(&mats, &q) {
            Ok(i) => i,
            Err((code, msg)) => { write_out(out_json, wrap_err(code, &msg)); return code; }
        };
        let m = &mats[idx];
        let mut issues = Vec::new();
        if let Some(mc) = m.get("missing_channels").and_then(|v| v.as_arr()) {
            for c in mc { if let Some(s) = c.as_str() { issues.push(Json::Str(format!("missing channel: {}", s))); } }
        }
        let mut sizes = BTreeSet::new();
        if let Some(cs) = m.get("channels").and_then(|v| v.as_obj()) {
            for (k, cv) in cs {
                if let Some(co) = cv.as_obj() {
                    let w = co.get("width").and_then(|v| v.as_u64()).unwrap_or(0);
                    let h = co.get("height").and_then(|v| v.as_u64()).unwrap_or(0);
                    if w == 0 || h == 0 { issues.push(Json::Str(format!("zero/unknown dimensions on {}", k))); }
                    else { sizes.insert((w, h)); }
                }
            }
        }
        if sizes.len() > 1 { issues.push(Json::Str("channel resolution mismatch".into())); }
        let mut rep = BTreeMap::new();
        rep.insert("ok".into(), Json::Bool(true));
        rep.insert("id".into(), m.get("id").cloned().unwrap_or(Json::Null));
        rep.insert("status".into(), Json::Str(if issues.is_empty() { "valid" } else { "warning" }.into()));
        rep.insert("issue_count".into(), Json::Num(issues.len() as f64));
        rep.insert("issues".into(), Json::Arr(issues));
        write_out(out_json, Json::Obj(rep).to_json());
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_validate_all(db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(db_path) else { return KR_ERR_INVALID; };
        let Ok(mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let valid = mats.iter().filter(|m| m.get("validation").and_then(|v| v.as_str()) == Some("valid")).count();
        let mut out = BTreeMap::new();
        out.insert("ok".into(), Json::Bool(true));
        out.insert("total".into(), Json::Num(mats.len() as f64));
        out.insert("valid".into(), Json::Num(valid as f64));
        out.insert("incomplete".into(), Json::Num((mats.len() - valid) as f64));
        write_out(out_json, Json::Obj(out).to_json());
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_duplicates(db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(db_path) else { return KR_ERR_INVALID; };
        let Ok(mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let mut by_hash: HashMap<String, Vec<String>> = HashMap::new();
        for m in &mats {
            let id = m.get("id").and_then(|v| v.as_str()).unwrap_or("");
            if let Some(cs) = m.get("channels").and_then(|v| v.as_obj()) {
                for (ck, cv) in cs {
                    if let Some(h) = cv.as_obj().and_then(|co| co.get("sha256")).and_then(|v| v.as_str()) {
                        if !h.is_empty() { by_hash.entry(h.into()).or_default().push(format!("{}:{}", id, ck)); }
                    }
                }
            }
        }
        let mut groups = Vec::new();
        for (h, refs) in by_hash {
            if refs.len() > 1 {
                let mut g = BTreeMap::new();
                g.insert("sha256".into(), Json::Str(h));
                g.insert("files".into(), Json::Arr(refs.into_iter().map(Json::Str).collect()));
                groups.push(Json::Obj(g));
            }
        }
        let mut out = BTreeMap::new();
        out.insert("ok".into(), Json::Bool(true));
        out.insert("duplicate_groups".into(), Json::Num(groups.len() as f64));
        out.insert("groups".into(), Json::Arr(groups));
        write_out(out_json, Json::Obj(out).to_json());
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_stats(db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(db_path) else { return KR_ERR_INVALID; };
        let Ok(mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let mut cats: BTreeMap<String, usize> = BTreeMap::new();
        let mut total_bytes = 0u64;
        let mut favs = 0usize;
        let mut with_alpha = 0usize;
        let mut total_channels = 0usize;
        for m in &mats {
            let c = m.get("category").and_then(|v| v.as_str()).unwrap_or("Unbekannt").to_string();
            *cats.entry(c).or_default() += 1;
            total_bytes += m.get("bytes").and_then(|v| v.as_u64()).unwrap_or(0);
            total_channels += m.get("channel_count").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
            if m.get("favorite").and_then(|v| v.as_bool()).unwrap_or(false) { favs += 1; }
            if m.get("has_alpha").and_then(|v| v.as_bool()).unwrap_or(false) { with_alpha += 1; }
        }
        let mut cobj = BTreeMap::new();
        for (k, v) in cats { cobj.insert(k, Json::Num(v as f64)); }
        let mut out = BTreeMap::new();
        out.insert("ok".into(), Json::Bool(true));
        out.insert("materials".into(), Json::Num(mats.len() as f64));
        out.insert("channels".into(), Json::Num(total_channels as f64));
        out.insert("favorites".into(), Json::Num(favs as f64));
        out.insert("with_alpha".into(), Json::Num(with_alpha as f64));
        out.insert("total_bytes".into(), Json::Num(total_bytes as f64));
        out.insert("categories".into(), Json::Obj(cobj));
        write_out(out_json, Json::Obj(out).to_json());
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

fn mutate_material<F>(db_path: *const c_char, id_or_name: *const c_char, out_json: *mut *mut c_char, f: F) -> i32
where F: FnOnce(&mut BTreeMap<String, Json>) + std::panic::UnwindSafe {
    catch_unwind(|| {
        let (Ok(dp), Ok(q)) = (c_to_str(db_path), c_to_str(id_or_name)) else { return KR_ERR_INVALID; };
        let Ok(mut mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let idx = match find_material_index(&mats, &q) {
            Ok(i) => i,
            Err((code, msg)) => { write_out(out_json, wrap_err(code, &msg)); return code; }
        };
        f(&mut mats[idx]);
        let mdir = fs::read_to_string(&dp).ok().and_then(|t| parse_json(&t).ok())
            .and_then(|j| j.as_obj().and_then(|o| o.get("materials_dir")).and_then(|v| v.as_str()).map(|s| s.to_string()))
            .unwrap_or_default();
        if let Err(e) = save_db_json(Path::new(&dp), &mdir, &mats, false) {
            write_out(out_json, wrap_err(KR_ERR_IO, &e)); return KR_ERR_IO;
        }
        write_out(out_json, Json::Obj(mats[idx].clone()).to_json());
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_rename(db_path: *const c_char, id_or_name: *const c_char, display_name: *const c_char, out_json: *mut *mut c_char) -> i32 {
    let Ok(dn) = c_to_str(display_name) else { return KR_ERR_INVALID; };
    mutate_material(db_path, id_or_name, out_json, |m| { m.insert("display_name".into(), Json::Str(dn)); })
}

#[no_mangle]
pub extern "C" fn kr_mat_categorize(db_path: *const c_char, id_or_name: *const c_char, category: *const c_char, out_json: *mut *mut c_char) -> i32 {
    let Ok(cat) = c_to_str(category) else { return KR_ERR_INVALID; };
    mutate_material(db_path, id_or_name, out_json, |m| {
        m.insert("category".into(), Json::Str(cat));
        m.insert("classification_status".into(), Json::Str("confirmed".into()));
    })
}

#[no_mangle]
pub extern "C" fn kr_mat_tag(db_path: *const c_char, id_or_name: *const c_char, add_csv: *const c_char, remove_csv: *const c_char, out_json: *mut *mut c_char) -> i32 {
    let add = c_to_str(add_csv).unwrap_or_default();
    let rem = c_to_str(remove_csv).unwrap_or_default();
    mutate_material(db_path, id_or_name, out_json, |m| {
        let mut set: BTreeSet<String> = m.get("tags").and_then(|v| v.as_arr())
            .map(|a| a.iter().filter_map(|x| x.as_str().map(|s| s.to_string())).collect())
            .unwrap_or_default();
        for t in add.split(',').map(str::trim).filter(|s| !s.is_empty()) { set.insert(t.into()); }
        for t in rem.split(',').map(str::trim).filter(|s| !s.is_empty()) { set.remove(t); }
        m.insert("tags".into(), Json::Arr(set.into_iter().map(Json::Str).collect()));
    })
}

#[no_mangle]
pub extern "C" fn kr_mat_favorite(db_path: *const c_char, id_or_name: *const c_char, value: i32, out_json: *mut *mut c_char) -> i32 {
    mutate_material(db_path, id_or_name, out_json, |m| { m.insert("favorite".into(), Json::Bool(value != 0)); })
}

#[no_mangle]
pub extern "C" fn kr_mat_zip_inspect(zip_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(zp) = c_to_str(zip_path) else { return KR_ERR_INVALID; };
        match zip_list_entries(Path::new(&zp)) {
            Ok((_, entries)) => {
                let arr: Vec<Json> = entries.iter().map(|e| {
                    let mut o = BTreeMap::new();
                    o.insert("name".into(), Json::Str(e.name.clone()));
                    o.insert("comp_size".into(), Json::Num(e.comp_size as f64));
                    o.insert("uncomp_size".into(), Json::Num(e.uncomp_size as f64));
                    o.insert("method".into(), Json::Num(e.method as f64));
                    Json::Obj(o)
                }).collect();
                let mut r = BTreeMap::new();
                r.insert("ok".into(), Json::Bool(true));
                r.insert("count".into(), Json::Num(arr.len() as f64));
                r.insert("entries".into(), Json::Arr(arr));
                write_out(out_json, Json::Obj(r).to_json());
                KR_OK
            }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_PARSE, &e)); KR_ERR_PARSE }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_zip_import(zip_path: *const c_char, materials_dir: *const c_char, db_path: *const c_char, no_overwrite: i32, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(zp), Ok(md), Ok(dp)) = (c_to_str(zip_path), c_to_str(materials_dir), c_to_str(db_path)) else { return KR_ERR_INVALID; };
        let (mut f, entries) = match zip_list_entries(Path::new(&zp)) {
            Ok(v) => v,
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_PARSE, &e)); return KR_ERR_PARSE; }
        };
        let mut extracted = 0usize;
        for e in &entries {
            if !is_supported_tex_ext(Path::new(&e.name)) { continue; }
            if !is_safe_rel_path(&e.name) {
                write_out(out_json, wrap_err(KR_ERR_SECURITY, "unsafe path in archive")); return KR_ERR_SECURITY;
            }
            let target = Path::new(&md).join(&e.name);
            if no_overwrite != 0 && target.exists() { continue; }
            match zip_extract_entry(&mut f, e) {
                Ok(data) => {
                    if let Some(p) = target.parent() { let _ = fs::create_dir_all(p); }
                    if fs::write(&target, &data).is_ok() { extracted += 1; }
                }
                Err(err) => { write_out(out_json, wrap_err(KR_ERR_SECURITY, &err)); return KR_ERR_SECURITY; }
            }
        }
        let _ = scan_library_impl(Path::new(&md), Path::new(&dp));
        write_out(out_json, format!("{{\"ok\":true,\"extracted\":{}}}", extracted));
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_zip_export(db_path: *const c_char, id_or_name: *const c_char, out_zip: *const c_char, no_overwrite: i32, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(dp), Ok(q), Ok(oz)) = (c_to_str(db_path), c_to_str(id_or_name), c_to_str(out_zip)) else { return KR_ERR_INVALID; };
        if no_overwrite != 0 && Path::new(&oz).exists() {
            write_out(out_json, wrap_err(KR_ERR_INVALID, "output zip exists and --no-overwrite set")); return KR_ERR_INVALID;
        }
        let Ok(txt) = fs::read_to_string(&dp) else { return KR_ERR_IO; };
        let Ok(root) = parse_json(&txt) else { return KR_ERR_PARSE; };
        let mdir = root.as_obj().and_then(|o| o.get("materials_dir")).and_then(|v| v.as_str()).unwrap_or("");
        let Ok(mats) = load_db_json(Path::new(&dp)) else { return KR_ERR_IO; };
        let idx = match find_material_index(&mats, &q) {
            Ok(i) => i,
            Err((code, msg)) => { write_out(out_json, wrap_err(code, &msg)); return code; }
        };
        let m = &mats[idx];
        let fld = m.get("folder").and_then(|v| v.as_str()).unwrap_or("");
        let mpath = Path::new(mdir).join(fld);
        let mut files = Vec::new();
        collect_files_recursive(&mpath, &mut files);
        let items: Vec<(String, PathBuf)> = files.into_iter().map(|fp| {
            let rel = fp.strip_prefix(&mpath).unwrap_or(&fp).to_string_lossy().replace('\\', "/");
            (format!("{}/{}", fld, rel), fp)
        }).collect();
        match zip_write_store(Path::new(&oz), &items) {
            Ok(bytes) => {
                write_out(out_json, format!("{{\"ok\":true,\"output\":{},\"files\":{},\"bytes\":{}}}", jesc(&oz), items.len(), bytes));
                KR_OK
            }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_IO, &e)); KR_ERR_IO }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_fbx_inspect(fbx_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(fp) = c_to_str(fbx_path) else { return KR_ERR_INVALID; };
        match fbx_inspect_impl(Path::new(&fp)) {
            Ok(j) => { write_out(out_json, j); KR_OK }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_PARSE, &e)); KR_ERR_PARSE }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_fbx_extract(fbx_path: *const c_char, out_dir: *const c_char, embedded_only: i32, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let (Ok(fp), Ok(od)) = (c_to_str(fbx_path), c_to_str(out_dir)) else { return KR_ERR_INVALID; };
        match fbx_extract_impl(Path::new(&fp), Path::new(&od), embedded_only != 0) {
            Ok(j) => { write_out(out_json, j); KR_OK }
            Err(e) => { write_out(out_json, wrap_err(KR_ERR_PARSE, &e)); KR_ERR_PARSE }
        }
    }).unwrap_or(KR_ERR_INTERNAL)
}

#[no_mangle]
pub extern "C" fn kr_mat_synthetic_bench(count: i32, out_db_path: *const c_char, out_json: *mut *mut c_char) -> i32 {
    catch_unwind(|| {
        let Ok(dp) = c_to_str(out_db_path) else { return KR_ERR_INVALID; };
        let n = count.clamp(1, 50000) as usize;
        let mut mats = Vec::with_capacity(n);
        let cats = ["Naturstein","Fels","Baumrinde","Gras","Blätter","Gefieder","Waldboden","Erde"];
        for i in 0..n {
            let mut m = BTreeMap::new();
            m.insert("id".into(), Json::Str(format!("synth_{:05}", i)));
            m.insert("folder".into(), Json::Str(format!("synth_{:05}", i)));
            m.insert("display_name".into(), Json::Str(format!("Synthetic Material {:05}", i)));
            m.insert("category".into(), Json::Str(cats[i % cats.len()].into()));
            m.insert("classification_status".into(), Json::Str("synthetic".into()));
            m.insert("tags".into(), Json::Arr(vec![Json::Str("synthetic".into()), Json::Str("benchmark".into())]));
            m.insert("favorite".into(), Json::Bool(i % 13 == 0));
            m.insert("max_width".into(), Json::Num(2048.0));
            m.insert("max_height".into(), Json::Num(2048.0));
            m.insert("bytes".into(), Json::Num(16777216.0));
            m.insert("channel_count".into(), Json::Num(6.0));
            m.insert("has_alpha".into(), Json::Bool(i % 5 == 0));
            m.insert("validation".into(), Json::Str("valid".into()));
            mats.push(m);
        }
        if let Err(e) = save_db_json(Path::new(&dp), "SYNTHETIC_TEST_ONLY", &mats, true) {
            write_out(out_json, wrap_err(KR_ERR_IO, &e)); return KR_ERR_IO;
        }
        let t0 = SystemTime::now();
        let _ = search_impl(Path::new(&dp), "Naturstein", "");
        let ms = t0.elapsed().map(|d| d.as_secs_f64() * 1000.0).unwrap_or(0.0);
        write_out(out_json, format!("{{\"ok\":true,\"synthetic\":true,\"count\":{},\"search_ms\":{:.3}}}", n, ms));
        KR_OK
    }).unwrap_or(KR_ERR_INTERNAL)
}
