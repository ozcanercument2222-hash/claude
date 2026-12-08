// Builds the character GLB and the ARU3D bundle.
//   node build.mjs           -> out/chibi.glb (meshopt) + out/aru3d.dev.js (fetches out/chibi.glb)
//   node build.mjs --release -> ../Resources/aru3d.js (GLB embedded as base64, minified)
// Run blender/chibi.py first: it writes out/chibi_raw.glb.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import * as esbuild from 'esbuild';
import { NodeIO } from '@gltf-transform/core';
import { ALL_EXTENSIONS } from '@gltf-transform/extensions';
import { dedup, prune, weld, meshopt } from '@gltf-transform/functions';
import { MeshoptEncoder } from 'meshoptimizer';

const here = path.dirname(fileURLToPath(import.meta.url));
const out = (p) => path.join(here, 'out', p);
const release = process.argv.includes('--release');

await MeshoptEncoder.ready;
const io = new NodeIO().registerExtensions(ALL_EXTENSIONS).registerDependencies({ 'meshopt.encoder': MeshoptEncoder });
const doc = await io.read(out('chibi_raw.glb'));
await doc.transform(dedup(), prune(), weld(), meshopt({ encoder: MeshoptEncoder, level: 'medium' }));
const glb = Buffer.from(await io.writeBinary(doc));
fs.writeFileSync(out('chibi.glb'), glb);
console.log(`chibi.glb ${(glb.length / 1024).toFixed(0)} KB (raw ${(fs.statSync(out('chibi_raw.glb')).size / 1024).toFixed(0)} KB)`);

const glbPlugin = {
  name: 'aru-glb',
  setup(b) {
    b.onResolve({ filter: /^aru:glb$/ }, () => ({ path: 'glb', namespace: 'aru' }));
    b.onLoad({ filter: /.*/, namespace: 'aru' }, () => ({
      contents: `export default ${release ? JSON.stringify(glb.toString('base64')) : 'null'};`,
      loader: 'js',
    }));
  },
};

const target = release ? path.join(here, '..', 'Resources', 'aru3d.js') : out('aru3d.dev.js');
await esbuild.build({
  entryPoints: [path.join(here, 'src', 'aru3d.js')],
  bundle: true,
  format: 'iife',
  minify: release,
  sourcemap: false,
  target: ['safari15'],
  legalComments: 'none',
  banner: { js: '/* Arugame 3D: three.js (MIT, mrdoob and contributors), meshoptimizer (MIT, Arseny Kapoulkine). */' },
  footer: { js: ';true;' },
  plugins: [glbPlugin],
  outfile: target,
});
console.log(`${path.relative(here, target)} ${(fs.statSync(target).size / 1024).toFixed(0)} KB`);
