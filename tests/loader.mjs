import { pathToFileURL } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';
const SRC = process.env.MT_SRC;
export async function resolve(spec, ctx, next) {
  let s = spec;
  if (s.startsWith('@/')) s = pathToFileURL(path.join(SRC, s.slice(2))).href;
  if ((s.startsWith('file:') || s.startsWith('.')) && !/\.[mc]?jsx?$/.test(s)) {
    const base = s.startsWith('.') ? new URL(s, ctx.parentURL) : new URL(s);
    for (const ext of ['.js', '.jsx', '/index.js']) {
      const p = base.pathname + ext;
      if (fs.existsSync(p)) return next(pathToFileURL(p).href, ctx);
    }
  }
  return next(s, ctx);
}
