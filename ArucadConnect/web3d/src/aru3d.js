// ARU3D: three.js side of Arugame: the home screen character (Home), the character creator (Stage) and the
// Arena lobby classroom (Classroom).
// Bundled by build.mjs into one IIFE (three subset + meshopt decoder + the character GLB as base64)
// that the app injects on demand. Exposes window.ARU3D.
import {
  WebGLRenderer, Scene, PerspectiveCamera, Group, Mesh, MeshStandardMaterial, MeshPhysicalMaterial, MeshBasicMaterial,
  CylinderGeometry, TorusGeometry, PlaneGeometry, CircleGeometry, CanvasTexture, DirectionalLight,
  HemisphereLight, AdditiveBlending, PMREMGenerator, NeutralToneMapping, SRGBColorSpace, Color, Vector3,
  BufferGeometry, Float32BufferAttribute, Quaternion, RepeatWrapping, BoxGeometry, Matrix3, Matrix4, Euler,
} from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { MeshoptDecoder } from 'three/examples/jsm/libs/meshopt_decoder.module.js';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';
import { clone as cloneSkinned } from 'three/examples/jsm/utils/SkeletonUtils.js';
import GLB from 'aru:glb';

// ------------------------------------------------------------------ options shown in the creator
export const OPTIONS = {
  skin: ['#f6d3bd', '#efc6a6', '#e3b08e', '#d39c76', '#bf8460', '#9c6644', '#6e4630'],
  hairC: ['#1b1715', '#3d2619', '#6b4429', '#c69c63', '#8d8d8d', '#e4e1da', '#9c3b26', '#2f5fd0', '#e58bb5'],
  eye: ['#4a2d1c', '#7a4a2c', '#8f6a2a', '#3f6e3a', '#3b6fb0', '#6d7a86'],
  hair: [],   // filled from the model: [{id, g}]
  fit: [],    // filled from the model: FITS whose parts exist
};
const HAIRS = [
  { id: 'messy', g: 'm', name: 'Dağınık' }, { id: 'short', g: 'm', name: 'Kısa' }, { id: 'spiky', g: 'm', name: 'Dikey' },
  { id: 'curly', g: 'm', name: 'Kıvırcık' }, { id: 'long', g: 'f', name: 'Uzun' }, { id: 'ponytail', g: 'f', name: 'At kuyruğu' },
  { id: 'bob', g: 'f', name: 'Küt' }, { id: 'bun', g: 'f', name: 'Topuz' },
];
const FITS = [
  { id: 'hoodie_black', name: 'Siyah kapüşonlu', top: 'hoodie', topC: '#1b1b20', bottom: 'cargo', botC: '#1c1c21', shoe: 'sneaker' },
  { id: 'hoodie_white', name: 'Beyaz kapüşonlu', top: 'hoodie', topC: '#e9e8e4', bottom: 'cargo', botC: '#2b2c31', shoe: 'sneaker' },
  { id: 'tee_black', name: 'Siyah tişört', top: 'tee', topC: '#1b1b20', bottom: 'cargo', botC: '#1c1c21', shoe: 'sneaker' },
  { id: 'puffer_black', name: 'Siyah mont', top: 'puffer', topC: '#18181c', bottom: 'cargo', botC: '#1c1c21', shoe: 'sneaker' },
  { id: 'tee_white', name: 'Beyaz tişört', top: 'tee', topC: '#f1f0eb', bottom: 'jeans', botC: '#3d5a86', shoe: 'sneaker' },
  { id: 'skirt_navy', name: 'Etekli', top: 'tee', topC: '#f1f0eb', bottom: 'skirt', botC: '#22304f', shoe: 'sneaker', g: 'f' },
];
const SHORT_SLEEVES = { tee: 1 };
const BARE_LEGS = { skirt: 1 };
export const DEFAULT = { g: 'm', skin: 0, hair: 'messy', hairC: 0, eye: 0, fit: 'hoodie_black' };

// ------------------------------------------------------------------ model loading
let G = null;
const ready = (async () => {
  let buf;
  if (GLB) {
    const bin = atob(GLB);
    const u8 = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) u8[i] = bin.charCodeAt(i);
    buf = u8.buffer;
  } else {
    buf = await (await fetch(window.ARU3D_GLB_URL || 'chibi.glb')).arrayBuffer();
  }
  G = await new GLTFLoader().setMeshoptDecoder(MeshoptDecoder).parseAsync(buf, '');
  const names = new Set();
  G.scene.traverse((o) => { if (o.isMesh) names.add(o.name); });
  OPTIONS.hair = HAIRS.filter((h) => names.has('Hair_' + h.id));
  const has = (grp, t) => [...names].some((n) => n === `${grp}_${t}` || n.startsWith(`${grp}_${t}_`));
  OPTIONS.fit = FITS.filter((f) => has('Top', f.top) && has('Bottom', f.bottom) && has('Shoes', f.shoe));
  return true;
})();

export function normalize(cfg) {
  const c = { ...DEFAULT, ...(cfg || {}) };
  if (!OPTIONS.hair.some((h) => h.id === c.hair)) c.hair = OPTIONS.hair[0] ? OPTIONS.hair[0].id : DEFAULT.hair;
  if (!OPTIONS.fit.some((f) => f.id === c.fit)) c.fit = OPTIONS.fit[0] ? OPTIONS.fit[0].id : DEFAULT.fit;
  for (const k of ['skin', 'hairC', 'eye']) c[k] = Math.max(0, Math.min(OPTIONS[k].length - 1, c[k] | 0));
  c.g = c.g === 'f' ? 'f' : 'm';
  return c;
}

// ------------------------------------------------------------------ one character instance
const tmpC = new Color();
class Avatar {
  constructor() {
    this.root = cloneSkinned(G.scene);
    this.meshes = [];
    const clones = new Map();
    this.root.traverse((o) => {
      if (!o.isMesh) return;
      o.frustumCulled = false;
      let m = clones.get(o.material);
      if (!m) {
        m = prepMaterial(o.material.clone());
        clones.set(o.material, m);
      }
      o.material = m;
      this.meshes.push(o);
    });
    this.mats = [...clones.values()];
    // One skeleton per character, so a frame uploads one bone texture instead of one per mesh. The meshes' inverse
    // bind matrices differ only by each mesh's own placement (B2 = B1·M); that difference moves into its bind matrix.
    let sk = null;
    this.root.traverse((o) => {
      if (!o.isSkinnedMesh) return;
      if (!sk) { sk = o.skeleton; return; }
      const s = o.skeleton;
      if (s === sk || s.bones.length !== sk.bones.length || !s.bones.every((x, i) => x === sk.bones[i])) return;
      const M = sk.boneInverses[0].clone().invert().multiply(s.boneInverses[0]);
      const near = (a, b) => a.elements.every((v, i) => Math.abs(v - b.elements[i]) < 1e-4 * (1 + Math.abs(v)));
      if (!s.boneInverses.every((B, i) => near(sk.boneInverses[i].clone().multiply(M), B))) return;
      o.skeleton = sk;
      o.bindMatrix.premultiply(M);                  // bindMatrixInverse stays the inverse of the original bind matrix
    });
    this.bones = {};
    this.root.traverse((o) => { if (o.isBone) this.bones[o.name] = o; });
    this.rest = {};
    for (const [n, b] of Object.entries(this.bones)) this.rest[n] = b.quaternion.clone();
  }

  set(cfg) {
    const c = normalize(cfg);
    const fit = FITS.find((f) => f.id === c.fit);
    for (const o of this.meshes) o.visible = visibleFor(o.name, c, fit);
    const skin = new Color(OPTIONS.skin[c.skin]);
    for (const m of this.mats) {
      switch (m.name) {
        case 'Skin': m.color.copy(skin); break;
        case 'Hair': m.color.set(OPTIONS.hairC[c.hairC]); break;
        case 'Brow': m.color.set(OPTIONS.hairC[c.hairC]).multiplyScalar(0.8); break;
        case 'Iris': m.color.set(OPTIONS.eye[c.eye]); break;
        case 'Mouth': m.color.copy(skin).multiply(tmpC.setRGB(0.62, 0.34, 0.30)); break;
        case 'LidLow': m.color.copy(skin).multiply(tmpC.setRGB(0.70, 0.48, 0.42)); break;
        case 'Top': m.color.set(fit.topC); break;
        case 'Bottom': m.color.set(fit.botC); break;
        default:
      }
    }
    this.cfg = c;
    return c;
  }

  idle(t) {
    const b = this.bones;
    const breathe = Math.sin(t * 1.7);
    if (b.spine) b.spine.quaternion.copy(this.rest.spine).multiply(q(0.008 * breathe, 0, 0));
    if (b.head) b.head.quaternion.copy(this.rest.head).multiply(q(0.01 * Math.sin(t * 0.9), 0.035 * Math.sin(t * 0.45), 0.012 * Math.sin(t * 0.6)));
    for (const s of ['L', 'R']) {
      const u = b['upper_arm' + s];
      if (u) u.quaternion.copy(this.rest['upper_arm' + s]).multiply(q(0.015 * breathe, 0, 0));
    }
  }

  // Turns a bone about an axis given in the character's own space (Y up, facing +Z, its left is +X),
  // whatever the bone's local frame is. Call while the root has no rotation of its own.
  rot(name, axis, angle) {
    const b = this.bones[name];
    if (!b) return;
    const pq = b.parent.getWorldQuaternion(new Quaternion());
    const qa = new Quaternion().setFromAxisAngle(axis, angle);
    b.quaternion.premultiply(pq.clone().invert().multiply(qa).multiply(pq));
    b.updateMatrixWorld(true);
  }

  // Seated on a chair: thighs forward, shins down, hands forward onto the desk. The pose becomes the rest pose,
  // so idle() breathes around it, and the root is lowered until the feet are back on the floor.
  sit() {
    const X = new Vector3(1, 0, 0), Y = new Vector3(0, 1, 0);
    this.root.updateMatrixWorld(true);
    const ankle0 = this.bones.footL ? this.bones.footL.getWorldPosition(new Vector3()).y : 0;
    for (const [s, k] of [['L', 1], ['R', -1]]) {
      this.rot('thigh' + s, X, -1.48);
      this.rot('thigh' + s, Y, 0.07 * k);
      this.rot('shin' + s, X, 1.40);
      this.rot('upper_arm' + s, X, -0.62);
      this.rot('upper_arm' + s, Y, -0.10 * k);
      this.rot('forearm' + s, X, -1.02);
    }
    this.rot('spine', X, 0.05);
    for (const [n, b] of Object.entries(this.bones)) this.rest[n] = b.quaternion.clone();
    const ankle1 = this.bones.footL ? this.bones.footL.getWorldPosition(new Vector3()).y : 0;
    this.drop = ankle0 - ankle1;
    this.seated = true;
  }

  // Right hand raised and waving (the teacher greets a student who has just come in).
  wavePrep() {
    const Z = new Vector3(0, 0, 1), X = new Vector3(1, 0, 0);
    const u = this.bones.upper_armR, f = this.bones.forearmR;
    if (!u || !f) return;
    this.root.updateMatrixWorld(true);
    this.rot('upper_armR', Z, -2.35);
    this.rot('upper_armR', X, -0.25);
    const up = u.quaternion.clone();
    this.rot('forearmR', Z, 0.25);
    const fa = f.quaternion.clone();
    this.rot('forearmR', Z, -0.75);
    const fb = f.quaternion.clone();
    u.quaternion.copy(this.rest.upper_armR);
    f.quaternion.copy(this.rest.forearmR);
    this.root.updateMatrixWorld(true);
    this.waveQ = { up, fa, fb };
  }

  wave(w, t) {
    const W = this.waveQ;
    if (!W || w <= 0) return;
    const u = this.bones.upper_armR, f = this.bones.forearmR;
    u.quaternion.slerpQuaternions(this.rest.upper_armR, W.up, w);
    _wq.slerpQuaternions(W.fa, W.fb, 0.5 + 0.5 * Math.sin(t * 13));
    f.quaternion.slerpQuaternions(this.rest.forearmR, _wq, w);
  }

  dispose() {
    for (const m of this.mats) m.dispose();
    this.root.removeFromParent();
  }
}
const _wq = new Quaternion();

const _qe = new Group();
function q(x, y, z) {
  _qe.rotation.set(x, y, z);
  return _qe.quaternion;
}

function visibleFor(n, c, fit) {
  const [grp, type] = n.split('_');
  if (grp === 'Hair') return type === c.hair;
  if (grp === 'Top') return type === fit.top;
  if (grp === 'Bottom') return type === fit.bottom;
  if (grp === 'Shoes') return type === fit.shoe;
  if (n === 'Skin_arms') return !!SHORT_SLEEVES[fit.top];
  if (n === 'Skin_legs') return !!BARE_LEGS[fit.bottom];
  if (n === 'Face_lashes' || n === 'Face_blush') return c.g === 'f';
  return true;
}

// Hair: anisotropic highlights. The model's hair UVs run u across each lock and v along it, so the highlight
// stretches across the locks into soft bands, as on real hair, instead of round plastic glints.
// Clothes: a little sheen, the soft rim light of brushed cotton and fleece.
const TUNE = (typeof window !== 'undefined' && window.ARU3D_TUNE) || {};   // dev-only overrides
function prepMaterial(m) {
  if (m.name === 'Hair') {
    return new MeshPhysicalMaterial({
      name: 'Hair', color: m.color.clone(), vertexColors: m.vertexColors, side: m.side, metalness: 0,
      roughness: TUNE.hairRough ?? 0.55, anisotropy: TUNE.aniso ?? 0, envMapIntensity: TUNE.hairEnv ?? 1.0,
      specularIntensity: TUNE.hairSpec ?? 1,
    });
  }
  if (m.name === 'Top' || m.name === 'Bottom') {
    return new MeshPhysicalMaterial({
      name: m.name, color: m.color.clone(), vertexColors: m.vertexColors, side: m.side,
      roughness: m.roughness, metalness: 0, sheen: 0.5, sheenRoughness: 0.6, sheenColor: new Color('#7d869a'),
    });
  }
  if (m.name === 'Blush') {
    m.transparent = true;
    m.opacity = 0.35;
    m.depthWrite = false;
  }
  if (m.name === 'Shine') {
    m.emissive.set('#ffffff');
    m.emissiveIntensity = 1.2;
  }
  return m;
}

// ------------------------------------------------------------------ rendering
function radialTexture(stops, size = 256) {
  const c = document.createElement('canvas');
  c.width = c.height = size;
  const g = c.getContext('2d');
  const gr = g.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
  for (const [o, col] of stops) gr.addColorStop(o, col);
  g.fillStyle = gr;
  g.fillRect(0, 0, size, size);
  const t = new CanvasTexture(c);
  t.colorSpace = SRGBColorSpace;
  return t;
}

function addLights(scene) {
  const key = new DirectionalLight('#fff0e0', 2.1);
  key.position.set(-1.4, 2.1, 2.3);
  const fill = new DirectionalLight('#cddcff', 0.45);
  fill.position.set(1.8, 0.8, 2.0);
  const rimR = new DirectionalLight('#5c9dff', 4.0);
  rimR.position.set(2.0, 1.5, -1.8);
  const rimL = new DirectionalLight('#3f7dff', 2.6);
  rimL.position.set(-2.0, 1.2, -1.8);
  scene.add(key, fill, rimR, rimL, new HemisphereLight('#a9c1ff', '#0a0f1c', 0.3));
}

function platform() {
  const g = new Group();
  const disc = new Mesh(new CylinderGeometry(0.41, 0.44, 0.05, 96),
    new MeshStandardMaterial({ color: '#0e1525', roughness: 0.38, metalness: 0.55 }));
  disc.position.y = -0.025;
  const top = new Mesh(new CircleGeometry(0.37, 96), new MeshStandardMaterial({ color: '#111a2c', roughness: 0.5, metalness: 0.3 }));
  top.rotation.x = -Math.PI / 2;
  top.position.y = 0.0006;
  const ring = new Mesh(new TorusGeometry(0.386, 0.005, 8, 192), new MeshBasicMaterial({ color: '#4aa3ff', toneMapped: false }));
  ring.rotation.x = Math.PI / 2;
  ring.position.y = 0.003;
  const halo = new Mesh(new PlaneGeometry(1.2, 1.2), new MeshBasicMaterial({
    map: radialTexture([[0, 'rgba(40,120,255,0)'], [0.56, 'rgba(40,120,255,0)'], [0.645, 'rgba(70,150,255,0.85)'],
      [0.70, 'rgba(40,110,255,0.22)'], [0.86, 'rgba(30,90,255,0)'], [1, 'rgba(30,90,255,0)']]),
    transparent: true, blending: AdditiveBlending, depthWrite: false, toneMapped: false,
  }));
  halo.rotation.x = -Math.PI / 2;
  halo.position.y = 0.002;
  const shadow = new Mesh(new PlaneGeometry(0.62, 0.42), new MeshBasicMaterial({
    map: radialTexture([[0, 'rgba(0,0,0,0.62)'], [0.45, 'rgba(0,0,0,0.30)'], [1, 'rgba(0,0,0,0)']]),
    transparent: true, depthWrite: false,
  }));
  shadow.rotation.x = -Math.PI / 2;
  shadow.position.y = 0.0025;
  g.add(disc, top, halo, ring, shadow);
  return g;
}

const VIEWS = {
  full: { fov: 28, pos: [0, 0.60, 2.42], at: [0, 0.475, 0] },
  head: { fov: 24, pos: [0, 0.86, 1.05], at: [0, 0.80, 0] },
  face: { fov: 11, pos: [0, 0.80, 1.05], at: [0, 0.765, 0] },
  outfit: { fov: 30, pos: [0, 0.42, 1.75], at: [0, 0.40, 0] },
};

export class Stage {
  constructor(canvas, opt = {}) {
    this.canvas = canvas;
    this.opt = opt;
    const r = (this.renderer = new WebGLRenderer({ canvas, antialias: true, alpha: true, preserveDrawingBuffer: !!opt.thumbs }));
    r.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    r.toneMapping = NeutralToneMapping;
    r.toneMappingExposure = 1.0;
    r.setClearColor(0x000000, 0);
    const s = (this.scene = new Scene());
    const pm = new PMREMGenerator(r);
    s.environment = pm.fromScene(new RoomEnvironment(), 0.04).texture;
    pm.dispose();
    s.environmentIntensity = 0.42;
    addLights(s);
    this.platform = platform();
    if (!opt.thumbs) s.add(this.platform);
    this.cam = new PerspectiveCamera(28, 1, 0.05, 20);
    this.yaw = opt.yaw || 0;
    this.yawTo = this.yaw;
    this.view(opt.view || 'full');
    this.avatar = null;
    this.t0 = performance.now();
    this.running = false;
    if (!opt.thumbs && !opt.still) this.bindDrag();
    this.resize();
  }

  view(name) {
    const v = VIEWS[name] || VIEWS.full;
    this.cam.fov = v.fov;
    this.cam.position.set(...v.pos);
    this.cam.lookAt(new Vector3(...v.at));
    this.cam.updateProjectionMatrix();
  }

  resize() {
    const w = this.canvas.clientWidth || this.canvas.width;
    const h = this.canvas.clientHeight || this.canvas.height;
    this.renderer.setSize(w, h, false);
    this.cam.aspect = w / h;
    this.cam.updateProjectionMatrix();
  }

  set(cfg) {
    if (!this.avatar) {
      this.avatar = new Avatar();
      this.scene.add(this.avatar.root);
    }
    const c = this.avatar.set(cfg);
    this.render();
    return c;
  }

  turn(dir) { this.yawTo += dir * Math.PI / 4; this.start(); }

  bindDrag() {
    let x0 = null;
    const el = this.canvas;
    el.style.touchAction = 'none';
    el.addEventListener('pointerdown', (e) => { x0 = e.clientX; el.setPointerCapture(e.pointerId); });
    el.addEventListener('pointermove', (e) => {
      if (x0 === null) return;
      this.yawTo += (e.clientX - x0) * 0.012;
      this.yaw = this.yawTo;
      x0 = e.clientX;
    });
    const up = () => { x0 = null; };
    el.addEventListener('pointerup', up);
    el.addEventListener('pointercancel', up);
  }

  frame(now) {
    const t = (now - this.t0) / 1000;
    this.yaw += (this.yawTo - this.yaw) * 0.18;
    if (this.avatar) {
      this.avatar.root.rotation.y = this.yaw;
      if (!this.opt.still) this.avatar.idle(t);
    }
    this.renderer.render(this.scene, this.cam);
  }

  render() { this.frame(performance.now()); }

  // The panel swaps screens by replacing HTML, so a stage whose canvas has left the page frees itself.
  start() {
    if (this.running) return;
    this.running = true;
    const loop = (now) => {
      if (!this.running) return;
      if (!this.canvas.isConnected) { this.dispose(); return; }
      this.frame(now);
      requestAnimationFrame(loop);
    };
    requestAnimationFrame(loop);
  }

  stop() { this.running = false; }

  snapshot(type = 'image/png') { this.render(); return this.canvas.toDataURL(type); }

  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    this.stop();
    this.renderer.dispose();
    this.renderer.forceContextLoss();    // iOS allows only a few live WebGL contexts per page
  }
}

// ------------------------------------------------------------------ home screen
// The live character standing on the platform baked into a pre-rendered department room (blender/rooms.py).
// The room image and this canvas share the Blender camera and the same cover crop, so the feet stay on the baked
// platform at any screen size. The canvas covers only the box around the character, and the idle loop runs at
// 30 fps: on a 3x phone that is about half a megapixel a frame at pixel ratio 2.
export const HOME_CAM = { fov: 45, pos: [0, 0.573, 2.388], at: [0, 0.54961, 1.38827] };
export const HOME_BOX = [0.2, 0.15, 0.8, 0.86];     // canvas box as fractions of the room image (x0, y0, x1, y1)

export class Home {
  constructor(canvas, theme = {}) {
    this.canvas = canvas;
    const r = (this.renderer = new WebGLRenderer({ canvas, antialias: true, alpha: true }));
    r.toneMapping = NeutralToneMapping;
    r.setClearColor(0x000000, 0);
    const s = (this.scene = new Scene());
    const pm = new PMREMGenerator(r);
    s.environment = pm.fromScene(new RoomEnvironment(), 0.04).texture;
    pm.dispose();
    s.environmentIntensity = 0.32;
    this.key = new DirectionalLight('#fff2e4', 1.9);
    this.key.position.set(-1.3, 2.3, 2.5);
    this.fill = new DirectionalLight('#e6ecff', 0.45);
    this.fill.position.set(1.7, 0.8, 2.2);
    this.rimL = new DirectionalLight('#ffffff', 3.0);
    this.rimL.position.set(-2.0, 1.4, -1.7);
    this.rimR = new DirectionalLight('#ffffff', 3.4);
    this.rimR.position.set(2.0, 1.6, -1.8);
    this.under = new DirectionalLight('#ffffff', 0.5);   // the platform ring lighting the shoes from below
    this.under.position.set(0, -1, 1.2);
    this.hemi = new HemisphereLight('#a9c1ff', '#0a0f1c', 0.3);
    s.add(this.key, this.fill, this.rimL, this.rimR, this.under, this.hemi);
    const shadow = new Mesh(new PlaneGeometry(0.6, 0.4), new MeshBasicMaterial({
      map: radialTexture([[0, 'rgba(0,0,0,0.66)'], [0.42, 'rgba(0,0,0,0.32)'], [1, 'rgba(0,0,0,0)']]),
      transparent: true, depthWrite: false,
    }));
    shadow.rotation.x = -Math.PI / 2;
    shadow.position.y = 0.001;
    s.add(shadow);
    this.cam = new PerspectiveCamera(HOME_CAM.fov, 0.6, 0.05, 30);
    this.cam.position.set(...HOME_CAM.pos);
    this.cam.lookAt(new Vector3(...HOME_CAM.at));
    this.yaw = -0.22;
    this.yawTo = this.yaw;
    this.still = typeof matchMedia === 'function' && matchMedia('(prefers-reduced-motion: reduce)').matches;
    this.t0 = performance.now();
    this.waveAt = 0;
    this.n = 0;
    this.avatar = null;
    this.theme(theme);
    this.bindDrag();
  }

  // theme: { accent, rim, key, sky, ground, env } as CSS colours / numbers; missing keys keep their value
  theme(t) {
    const a = t.accent || '#4aa3ff';
    this.rimL.color.set(t.rim || a);
    this.rimR.color.set(t.rim2 || t.rim || a);
    this.under.color.set(a);
    if (t.key) this.key.color.set(t.key);
    this.hemi.color.set(t.sky || a).lerp(new Color('#ffffff'), 0.55);
    this.hemi.groundColor.set(t.ground || '#0a0f1c');
    if (t.env != null) this.scene.environmentIntensity = t.env;
    this.render();
  }

  // crop: how the panel placed the room image: scale s, offset (ox, oy) in CSS px, natural size iw x ih
  layout(crop) {
    const { s, ox, oy, iw, ih } = crop;
    const [x0, y0, x1, y1] = HOME_BOX;
    const bx = x0 * iw, by = y0 * ih, bw = (x1 - x0) * iw, bh = (y1 - y0) * ih;
    const st = this.canvas.style;
    st.left = `${ox + bx * s}px`;
    st.top = `${oy + by * s}px`;
    st.width = `${bw * s}px`;
    st.height = `${bh * s}px`;
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.setSize(bw * s, bh * s, false);
    this.cam.aspect = iw / ih;
    this.cam.setViewOffset(iw, ih, bx, by, bw, bh);
    this.render();
  }

  set(cfg) {
    if (!this.avatar) {
      this.avatar = new Avatar();
      this.avatar.wavePrep();
      this.scene.add(this.avatar.root);
    }
    const c = this.avatar.set(cfg);
    this.render();
    return c;
  }

  wave() { this.waveAt = performance.now(); }

  bindDrag() {
    let x0 = null, moved = 0;
    const el = this.canvas;
    el.style.touchAction = 'none';
    el.addEventListener('pointerdown', (e) => { x0 = e.clientX; moved = 0; el.setPointerCapture(e.pointerId); });
    el.addEventListener('pointermove', (e) => {
      if (x0 === null) return;
      moved += Math.abs(e.clientX - x0);
      this.yawTo += (e.clientX - x0) * 0.012;
      this.yaw = this.yawTo;
      x0 = e.clientX;
    });
    const up = () => {
      if (x0 !== null && moved < 6) this.wave();       // a tap: the character waves back
      x0 = null;
    };
    el.addEventListener('pointerup', up);
    el.addEventListener('pointercancel', () => { x0 = null; });
  }

  frame(now) {
    const t = (now - this.t0) / 1000;
    this.yaw += (this.yawTo - this.yaw) * 0.18;
    const a = this.avatar;
    if (a) {
      if (!this.still) a.idle(t);
      const wt = this.waveAt ? (now - this.waveAt) / 1000 : 9;
      if (wt < 2.2) a.wave(Math.min(1, wt / 0.3, (2.2 - wt) / 0.4), t);
      a.root.rotation.y = this.yaw;
    }
    this.renderer.render(this.scene, this.cam);
  }

  render() { if (!this.disposed) this.frame(performance.now()); }

  start() {
    if (this.running || this.disposed) return;
    this.running = true;
    const loop = (now) => {
      if (!this.running) return;
      if (!this.canvas.isConnected) { this.dispose(); return; }
      const busy = Math.abs(this.yawTo - this.yaw) > 0.002 || (this.waveAt && now - this.waveAt < 2300);
      if (busy || (!this.still && (this.n++ & 1) === 0)) this.frame(now);
      requestAnimationFrame(loop);
    };
    requestAnimationFrame(loop);
  }

  stop() { this.running = false; }

  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    this.stop();
    if (this.avatar) this.avatar.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
  }
}

// Thumbnails for the option rows: hair styles on the current head, outfits without the body.
// One small off-screen stage (one WebGL context) renders every thumbnail and the profile portrait.
let thumbStage = null;
const THUMB = 160;
function thumbStageGet() {
  if (!thumbStage) {
    const c = document.createElement('canvas');
    c.width = c.height = THUMB;
    c.style.width = c.style.height = THUMB + 'px';
    thumbStage = new Stage(c, { thumbs: true, still: true });
    thumbStage.renderer.setPixelRatio(1);
    thumbStage.renderer.setSize(THUMB, THUMB, false);
    thumbStage.cam.aspect = 1;
  }
  return thumbStage;
}

// Head-and-shoulders portrait on the app's navy disc, as a small JPEG data URL (stored with the profile,
// so the Arugame home can show the character without loading 3D).
export function portrait(cfg, size = 112) {
  const st = thumbStageGet();
  st.view('head');
  st.set(normalize(cfg));
  st.render();
  const c = document.createElement('canvas');
  c.width = c.height = size;
  const g = c.getContext('2d');
  const gr = g.createRadialGradient(size / 2, size * 0.42, 0, size / 2, size * 0.42, size * 0.7);
  gr.addColorStop(0, '#24385f');
  gr.addColorStop(1, '#0c1426');
  g.fillStyle = gr;
  g.fillRect(0, 0, size, size);
  g.drawImage(st.canvas, 0, 0, size, size);
  return c.toDataURL('image/jpeg', 0.86);
}

export function thumbs(kind, cfg, size = THUMB) {
  const st = thumbStageGet();
  const base = normalize(cfg);
  const out = [];
  if (kind === 'hair') {
    st.view('head');
    for (const h of OPTIONS.hair) {
      st.set({ ...base, hair: h.id });
      out.push({ id: h.id, url: st.snapshot() });
    }
  } else if (kind === 'fit') {
    st.view('outfit');
    for (const f of OPTIONS.fit) {
      st.set({ ...base, fit: f.id });
      for (const o of st.avatar.meshes) if (!/^(Top|Bottom)_/.test(o.name)) o.visible = false;
      out.push({ id: f.id, url: st.snapshot() });
    }
    st.set(base);
  }
  return out;
}

// ------------------------------------------------------------------ classroom (Arena lobby)
// An open-top diorama seen from the front right: the board with the class code on the left wall, the teacher
// standing in front of it, the students seated at desks facing the front, so their faces show.
// Static furniture is merged into one vertex-coloured mesh; names are HTML labels over the canvas.

// A character for a player who has not made one yet, the same every time for the same id.
export function auto(seed) {
  let h = 2166136261;
  for (const ch of String(seed)) { h ^= ch.charCodeAt(0); h = Math.imul(h, 16777619); }
  const r = (n) => { h ^= h >>> 13; h = Math.imul(h, 0x5bd1e995); h ^= h >>> 15; return (h >>> 0) % n; };
  const g = r(2) ? 'f' : 'm';
  const hairs = OPTIONS.hair.filter((x) => x.g === g);
  const fits = OPTIONS.fit.filter((f) => !f.g || f.g === g);
  return {
    g, skin: r(OPTIONS.skin.length), hair: (hairs[r(hairs.length)] || OPTIONS.hair[0] || {}).id,
    hairC: [0, 0, 1, 1, 2, 3, 6][r(7)], eye: r(OPTIONS.eye.length), fit: (fits[r(fits.length)] || OPTIONS.fit[0] || {}).id,
  };
}

const UNIT_BOX = new BoxGeometry(1, 1, 1);
const UNIT_CYL = new CylinderGeometry(1, 1, 1, 20);
const UNIT_CONE = new CylinderGeometry(0, 1, 1, 7);
const _m4 = new Matrix4(), _m3 = new Matrix3(), _v = new Vector3(), _n = new Vector3(), _e = new Euler(), _qq = new Quaternion();

// Collects transformed copies of small geometries with a flat colour each, then becomes one mesh.
class Batch {
  constructor() { this.p = []; this.n = []; this.c = []; this.i = []; }
  add(geo, m, col) {
    const c = new Color(col);
    _m3.getNormalMatrix(m);
    const P = geo.attributes.position, N = geo.attributes.normal, base = this.p.length / 3;
    for (let k = 0; k < P.count; k++) {
      _v.fromBufferAttribute(P, k).applyMatrix4(m);
      _n.fromBufferAttribute(N, k).applyMatrix3(_m3).normalize();
      this.p.push(_v.x, _v.y, _v.z);
      this.n.push(_n.x, _n.y, _n.z);
      this.c.push(c.r, c.g, c.b);
    }
    if (geo.index) for (let k = 0; k < geo.index.count; k++) this.i.push(base + geo.index.getX(k));
    else for (let k = 0; k < P.count; k++) this.i.push(base + k);
  }
  shape(geo, x, y, z, sx, sy, sz, col, rx = 0, ry = 0, rz = 0) {
    _m4.compose(_v.set(x, y, z), _qq.setFromEuler(_e.set(rx, ry, rz)), _n.set(sx, sy, sz));
    this.add(geo, _m4.clone(), col);
  }
  box(x, y, z, w, h, d, col, rx, ry, rz) { this.shape(UNIT_BOX, x, y, z, w, h, d, col, rx, ry, rz); }
  mesh(mat) {
    const g = new BufferGeometry();
    g.setAttribute('position', new Float32BufferAttribute(this.p, 3));
    g.setAttribute('normal', new Float32BufferAttribute(this.n, 3));
    g.setAttribute('color', new Float32BufferAttribute(this.c, 3));
    g.setIndex(this.i);
    return new Mesh(g, mat);
  }
}

function canvasTex(w, h, draw) {
  const c = document.createElement('canvas');
  c.width = w;
  c.height = h;
  draw(c.getContext('2d'), w, h);
  const t = new CanvasTexture(c);
  t.colorSpace = SRGBColorSpace;
  return t;
}

// Seeded so the floor looks the same every time.
function rng(s) { return () => { s = (s * 1664525 + 1013904223) >>> 0; return s / 4294967296; }; }

function floorTex() {
  const R = rng(7);
  const t = canvasTex(512, 512, (g, w, h) => {
    const ph = 64;
    for (let y = 0; y < h; y += ph) {
      let x = -Math.floor(R() * 200);
      while (x < w) {
        const len = 150 + R() * 170, k = 0.9 + R() * 0.16;
        g.fillStyle = `rgb(${Math.round(201 * k)},${Math.round(148 * k)},${Math.round(92 * k)})`;
        g.fillRect(x, y, len, ph);
        g.globalAlpha = 0.10;
        g.strokeStyle = '#6b3f1a';
        for (let j = 0; j < 5; j++) {                      // grain
          const yy = y + 8 + R() * (ph - 16);
          g.beginPath(); g.moveTo(x, yy); g.bezierCurveTo(x + len * 0.3, yy + 4, x + len * 0.6, yy - 4, x + len, yy); g.stroke();
        }
        g.globalAlpha = 1;
        g.fillStyle = 'rgba(70,40,15,0.55)';
        g.fillRect(x, y, 2, ph);                           // butt joint
        x += len;
      }
      g.fillStyle = 'rgba(70,40,15,0.6)';
      g.fillRect(0, y, w, 2);                              // seam between planks
    }
  });
  t.wrapS = t.wrapT = RepeatWrapping;
  return t;
}

const CHALK = "'Chalkboard SE','Chalkduster','Comic Sans MS','Marker Felt',cursive";
function drawBoard(g, w, h, code, game) {
  const gr = g.createRadialGradient(w * 0.5, h * 0.45, 0, w * 0.5, h * 0.45, w * 0.6);
  gr.addColorStop(0, '#3a6b55');
  gr.addColorStop(1, '#244a3b');
  g.fillStyle = gr;
  g.fillRect(0, 0, w, h);
  const R = rng(3);
  g.strokeStyle = 'rgba(255,255,255,0.05)';
  g.lineWidth = 26;
  g.lineCap = 'round';
  for (let i = 0; i < 9; i++) {                            // wiped chalk
    const x = R() * w, y = R() * h;
    g.beginPath(); g.moveTo(x, y); g.lineTo(x + 120 + R() * 160, y + (R() - 0.5) * 40); g.stroke();
  }
  g.textAlign = 'center';
  g.textBaseline = 'middle';
  g.shadowColor = 'rgba(255,255,255,0.35)';
  g.shadowBlur = 6;
  g.fillStyle = '#f4f1e6';
  g.font = `700 ${Math.round(h * 0.30)}px ${CHALK}`;
  g.fillText(code ? `Sınıf ${code}` : 'Sınıf', w * 0.6, h * 0.38);
  g.fillStyle = '#ffe27a';
  g.font = `700 ${Math.round(h * 0.17)}px ${CHALK}`;
  g.fillText(game === 'harf' ? 'Harf Avı' : 'Bilgi yarışması', w * 0.6, h * 0.72);
  g.shadowBlur = 0;
  g.strokeStyle = 'rgba(244,241,230,0.85)';                // a chalk star
  g.lineWidth = 6;
  const cx = w * 0.14, cy = h * 0.34, r1 = h * 0.12, r2 = r1 * 0.45;
  g.beginPath();
  for (let i = 0; i <= 10; i++) {
    const a = -Math.PI / 2 + (i * Math.PI) / 5, r = i % 2 ? r2 : r1;
    g[i ? 'lineTo' : 'moveTo'](cx + Math.cos(a) * r, cy + Math.sin(a) * r);
  }
  g.stroke();
}

function bannerTex() {
  const L = 'ABCDEFGHIJ', cols = ['#e8505b', '#ffc93c', '#12a37d', '#3a8dde', '#8e5bd6'];
  return canvasTex(1280, 128, (g, w, h) => {
    const s = w / L.length;
    g.textAlign = 'center';
    g.textBaseline = 'middle';
    g.font = `800 ${Math.round(h * 0.62)}px 'Avenir Next','Helvetica Neue',Arial,sans-serif`;
    for (let i = 0; i < L.length; i++) {
      g.fillStyle = cols[i % cols.length];
      g.beginPath();
      g.roundRect ? g.roundRect(i * s + 8, 8, s - 16, h - 16, 14) : g.rect(i * s + 8, 8, s - 16, h - 16);
      g.fill();
      g.fillStyle = '#ffffff';
      g.fillText(L[i], i * s + s / 2, h / 2 + 4);
    }
  });
}

const SEAT_COLS = 4, SEAT_MAX = 16, COL_W = 0.80, ROW_D = 0.92, WALL_H = 1.25, RW = 4.0;
const CHAIRS = ['#2e3192', '#ffc93c', '#12a37d', '#e8505b'];
const CAM_AZ = 0.56, CAM_EL = 0.64, CAM_FOV = 30;

export class Classroom {
  constructor(host) {
    this.host = host;
    host.textContent = '';
    this.canvas = document.createElement('canvas');
    this.canvas.className = 'cls-c';
    this.labels = document.createElement('div');
    this.labels.className = 'cls-l';
    host.append(this.canvas, this.labels);
    const r = (this.renderer = new WebGLRenderer({ canvas: this.canvas, antialias: true, alpha: true }));
    r.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    r.toneMapping = NeutralToneMapping;
    r.setClearColor(0x000000, 0);
    const s = (this.scene = new Scene());
    const pm = new PMREMGenerator(r);
    s.environment = pm.fromScene(new RoomEnvironment(), 0.04).texture;
    pm.dispose();
    s.environmentIntensity = 0.35;
    const key = new DirectionalLight('#fff3e2', 2.0);
    key.position.set(2.5, 5, 4);
    const fill = new DirectionalLight('#dfe7ff', 0.55);
    fill.position.set(-4, 3, 3);
    s.add(key, fill, new HemisphereLight('#ffffff', '#c9b393', 1.25));
    this.cam = new PerspectiveCamera(CAM_FOV, 1, 0.1, 60);
    this.solidMat = new MeshStandardMaterial({ vertexColors: true, roughness: 0.72, metalness: 0 });
    this.glowMat = new MeshBasicMaterial({ vertexColors: true, toneMapped: false });
    this.floorT = floorTex();
    this.floorT.anisotropy = Math.min(8, r.capabilities.getMaxAnisotropy());
    this.floor = new Mesh(new PlaneGeometry(1, 1), new MeshStandardMaterial({ map: this.floorT, roughness: 0.62 }));
    this.floor.rotation.x = -Math.PI / 2;
    this.boardC = document.createElement('canvas');
    this.boardC.width = 1024;
    this.boardC.height = 430;
    this.boardT = new CanvasTexture(this.boardC);
    this.boardT.colorSpace = SRGBColorSpace;
    this.boardT.anisotropy = this.floorT.anisotropy;
    this.board = new Mesh(new PlaneGeometry(1.5, 0.63), new MeshStandardMaterial({ map: this.boardT, roughness: 0.92 }));
    this.board.rotation.y = Math.PI / 2;
    this.bannerT = bannerTex();
    this.banner = new Mesh(new PlaneGeometry(2.4, 0.24), new MeshBasicMaterial({ map: this.bannerT, toneMapped: false }));
    this.blobT = radialTexture([[0, 'rgba(40,22,8,0.42)'], [0.5, 'rgba(40,22,8,0.2)'], [1, 'rgba(40,22,8,0)']], 128);
    this.blobMat = new MeshBasicMaterial({ map: this.blobT, transparent: true, depthWrite: false });
    this.blobGeo = new PlaneGeometry(1, 1);
    s.add(this.floor, this.board, this.banner);
    this.room = new Group();
    s.add(this.room);
    this.seats = new Map();        // id -> {av, seat, el, born}
    this.rows = 0;
    this.still = !!(window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches);
    this.t0 = performance.now();
    this.last = 0;
    if (window.ResizeObserver) {
      this.ro = new ResizeObserver(() => this.resize());
      this.ro.observe(host);
    }
    this.resize();
  }

  // The room grows a row at a time, two to four rows of four desks.
  build(rows) {
    this.rows = rows;
    for (const o of [...this.room.children]) { if (o.geometry !== this.blobGeo) o.geometry.dispose(); this.room.remove(o); }
    const RD = 1.32 + (rows - 1) * ROW_D, x0 = -RW / 2, x1 = RW / 2, z0 = -RD / 2, z1 = RD / 2;
    this.dim = { RD, x0, x1, z0, z1 };
    const S = new Batch(), L = new Batch();
    // base, walls with a darker dado, lighter cut tops
    S.box(0, -0.082, 0, RW + 0.16, 0.16, RD + 0.16, '#272a63');
    S.box(0, WALL_H / 2, z0 - 0.04, RW + 0.16, WALL_H, 0.08, '#e9edf8');
    S.box(x0 - 0.04, WALL_H / 2, 0.04, 0.08, WALL_H, RD + 0.08, '#e3e8f6');
    S.box(0, WALL_H + 0.006, z0 - 0.04, RW + 0.16, 0.012, 0.08, '#ffffff');
    S.box(x0 - 0.04, WALL_H + 0.006, 0.04, 0.08, 0.012, RD + 0.08, '#ffffff');
    S.box(0, 0.15, z0 + 0.006, RW, 0.30, 0.012, '#c9d1ec');
    S.box(x0 + 0.006, 0.15, 0, 0.012, 0.30, RD, '#c4cdea');
    S.box(0, 0.305, z0 + 0.014, RW, 0.024, 0.02, '#ffffff');
    S.box(x0 + 0.014, 0.305, 0, 0.02, 0.024, RD, '#ffffff');
    // windows on the back wall
    for (const wx of [-0.15, 1.15]) {
      S.box(wx, 0.74, z0 + 0.015, 0.74, 0.56, 0.03, '#ffffff');
      L.box(wx, 0.74, z0 + 0.032, 0.64, 0.46, 0.01, '#bfe1ff');
      S.box(wx, 0.74, z0 + 0.042, 0.025, 0.46, 0.012, '#ffffff');
      S.box(wx, 0.74, z0 + 0.042, 0.64, 0.025, 0.012, '#ffffff');
      S.box(wx, 0.455, z0 + 0.05, 0.80, 0.025, 0.07, '#f4f5fb');
    }
    // cork board with notes, a clock, a plant
    S.box(-1.35, 0.74, z0 + 0.012, 0.56, 0.42, 0.024, '#b8875a');
    for (const [nx, ny, c, a] of [[-1.5, 0.82, '#ffd84d', 0.08], [-1.3, 0.85, '#ff9db0', -0.1], [-1.16, 0.76, '#8fd3ff', 0.05],
      [-1.46, 0.64, '#b6f09c', -0.06], [-1.25, 0.63, '#ffffff', 0.1]]) S.box(nx, ny, z0 + 0.03, 0.11, 0.11, 0.006, c, 0, 0, a);
    S.shape(UNIT_CYL, -1.35, 1.1, z0 + 0.02, 0.085, 0.02, 0.085, '#ffffff', Math.PI / 2);
    S.shape(UNIT_CYL, -1.35, 1.1, z0 + 0.012, 0.1, 0.02, 0.1, '#2e3192', Math.PI / 2);
    S.box(-1.35, 1.13, z0 + 0.034, 0.012, 0.06, 0.006, '#16143a');
    S.box(-1.33, 1.1, z0 + 0.036, 0.05, 0.01, 0.006, '#16143a', 0, 0, -0.5);
    S.box(x1 - 0.22, 0.09, z0 + 0.22, 0.2, 0.18, 0.2, '#e07a5f');
    S.box(x1 - 0.22, 0.185, z0 + 0.22, 0.17, 0.012, 0.17, '#5a3b22');
    for (let i = 0; i < 7; i++) {
      const a = (i / 7) * Math.PI * 2;
      S.shape(UNIT_CONE, x1 - 0.22 + Math.sin(a) * 0.05, 0.38, z0 + 0.22 + Math.cos(a) * 0.05, 0.05, 0.42, 0.05,
        i % 2 ? '#2f9a5f' : '#45b873', Math.cos(a) * 0.35, 0, -Math.sin(a) * 0.35);
    }
    // board frame and chalk tray on the left wall
    const bz = z1 - 1.12;
    this.board.position.set(x0 + 0.024, 0.80, bz);
    S.box(x0 + 0.01, 0.80, bz, 0.02, 0.71, 1.58, '#8b5a2b');
    S.box(x0 + 0.055, 0.47, bz, 0.07, 0.025, 1.4, '#8b5a2b');
    S.box(x0 + 0.06, 0.49, bz - 0.35, 0.02, 0.015, 0.07, '#ffffff', 0, 0.3);
    this.banner.position.set(0.5, 1.14, z0 + 0.012);
    // teacher's desk along the left wall, with books and a mug
    const tx = x0 + 0.30, tz = z1 - 1.18;
    S.box(tx, 0.395, tz, 0.44, 0.03, 0.84, '#d7a56a');
    S.box(tx, 0.19, tz, 0.40, 0.38, 0.80, '#2e3192');
    S.box(tx + 0.18, 0.2, tz, 0.012, 0.3, 0.6, '#3d41a8');
    for (const [i, c] of [[0, '#e8505b'], [1, '#ffc93c'], [2, '#12a37d']]) S.box(tx - 0.02, 0.425 + i * 0.03, tz - 0.22, 0.2, 0.028, 0.26 - i * 0.02, c, 0, 0.15 * i);
    S.shape(UNIT_CYL, tx, 0.45, tz + 0.2, 0.035, 0.08, 0.035, '#ffffff');
    // desks and chairs
    this.seatPos = [];
    for (let rI = 0; rI < rows; rI++) {
      for (let c = 0; c < SEAT_COLS; c++) {
        const x = 0.30 + (c - 1.5) * COL_W, z = z1 - 0.86 - rI * ROW_D, dz = z + 0.22, col = CHAIRS[(c + rI) % CHAIRS.length];
        this.seatPos.push({ x, z });
        S.box(x, 0.355, dz, 0.48, 0.03, 0.31, '#d7a56a');
        S.box(x, 0.30, dz - 0.02, 0.42, 0.018, 0.25, '#3b4060');
        for (const [lx, lz] of [[-0.21, -0.12], [0.21, -0.12], [-0.21, 0.13], [0.21, 0.13]]) S.box(x + lx, 0.17, dz + lz, 0.024, 0.34, 0.024, '#4a4f6a');
        S.box(x + 0.09, 0.375, dz + 0.02, 0.13, 0.012, 0.17, '#ffffff', 0, 0.2);
        S.box(x, 0.165, z - 0.02, 0.25, 0.03, 0.22, col);
        S.box(x, 0.33, z - 0.14, 0.25, 0.15, 0.024, col, -0.1);
        for (const lx of [-0.1, 0.1]) {
          S.box(x + lx, 0.25, z - 0.13, 0.018, 0.18, 0.018, '#4a4f6a');
          for (const lz of [-0.1, 0.07]) S.box(x + lx, 0.075, z - 0.02 + lz, 0.018, 0.15, 0.018, '#4a4f6a');
        }
      }
    }
    this.room.add(S.mesh(this.solidMat), L.mesh(this.glowMat));
    for (const p of this.seatPos) this.room.add(this.blob(p.x, p.z + 0.08, 0.7, 0.62));
    this.floor.scale.set(RW, RD, 1);
    this.floorT.repeat.set(RW / 1.4, RD / 1.4);
    const T = (this.tpos = { x: x0 + 0.46, z: z1 - 0.26 });
    this.room.add(this.blob(T.x, T.z, 0.5, 0.42));
    this.fit();
  }

  blob(x, z, w, d) {
    const m = new Mesh(this.blobGeo, this.blobMat);
    m.rotation.x = -Math.PI / 2;
    m.scale.set(w, d, 1);
    m.position.set(x, 0.003, z);
    return m;
  }

  // Camera from the front right; the distance is the smallest that keeps the whole diorama in the frame.
  fit() {
    if (!this.dim) return;
    const { x0, x1, z0, z1 } = this.dim, c = this.cam;
    const pts = [];
    for (const x of [x0 - 0.08, x1 + 0.08]) for (const y of [-0.16, WALL_H + 0.05]) for (const z of [z0 - 0.08, z1 + 0.08]) pts.push(new Vector3(x, y, z));
    pts.push(new Vector3(this.tpos.x, 1.32, this.tpos.z));
    const dir = new Vector3(Math.sin(CAM_AZ) * Math.cos(CAM_EL), Math.sin(CAM_EL), Math.cos(CAM_AZ) * Math.cos(CAM_EL));
    const target = new Vector3(0, 0.45, 0);
    const span = () => {
      c.position.copy(target).addScaledVector(dir, this.dist);
      c.lookAt(target);
      c.updateMatrixWorld(true);
      let a = 1e9, b = -1e9, e = 1e9, f = -1e9;
      for (const p of pts) { const q = p.clone().project(c); a = Math.min(a, q.x); b = Math.max(b, q.x); e = Math.min(e, q.y); f = Math.max(f, q.y); }
      return { a, b, e, f };
    };
    for (let pass = 0; pass < 3; pass++) {
      let lo = 2, hi = 40;
      for (let i = 0; i < 26; i++) {
        this.dist = (lo + hi) / 2;
        const s = span();
        if (Math.max(-s.a, s.b, -s.e, s.f) > 0.97) lo = this.dist; else hi = this.dist;
      }
      this.dist = hi;
      const s = span();                                    // re-centre the picture, then fit again
      const hy = Math.tan((c.fov * Math.PI) / 360) * this.dist, hx = hy * c.aspect;
      const right = new Vector3().setFromMatrixColumn(c.matrixWorld, 0), up = new Vector3().setFromMatrixColumn(c.matrixWorld, 1);
      target.addScaledVector(right, ((s.a + s.b) / 2) * hx).addScaledVector(up, ((s.e + s.f) / 2) * hy);
    }
    span();
    c.updateProjectionMatrix();
    this.place();
  }

  resize() {
    const w = this.host.clientWidth, h = this.host.clientHeight;
    if (!w || !h || (w === this.w && h === this.h)) return;
    this.w = w;
    this.h = h;
    this.renderer.setSize(w, h, false);
    this.cam.aspect = w / h;
    this.cam.updateProjectionMatrix();
    this.fit();
    this.draw();
  }

  // d = {code, game, teacher: {name, av}, students: [{id, name, av, me}]}
  update(d) {
    if (this.disposed) return;
    const first = !this.teacher;
    const list = (d.students || []).slice(0, SEAT_MAX);
    const rows = Math.max(2, Math.min(4, Math.ceil(list.length / SEAT_COLS)));
    if (rows !== this.rows) this.build(rows);
    const bk = `${d.code}|${d.game}`;
    if (bk !== this.boardKey) {
      this.boardKey = bk;
      drawBoard(this.boardC.getContext('2d'), this.boardC.width, this.boardC.height, d.code, d.game);
      this.boardT.needsUpdate = true;
    }
    const t = d.teacher || {}, tcfg = t.av || auto('t:' + (t.name || ''));
    if (!this.teacher) {
      const av = new Avatar();
      av.set(tcfg);
      av.wavePrep();
      this.scene.add(av.root);
      this.teacher = { av, key: JSON.stringify(tcfg), el: this.label('cls-t') };
    } else if (JSON.stringify(tcfg) !== this.teacher.key) {
      this.teacher.av.set(tcfg);
      this.teacher.key = JSON.stringify(tcfg);
    }
    this.teacher.el.innerHTML = `<small>Öğretmen</small>${esc(t.name || '')}`;
    this.teacher.el.classList.toggle('me', !!t.me);
    const ids = new Set(list.map((p) => p.id));
    for (const [id, s] of this.seats) if (!ids.has(id)) { s.av.dispose(); s.el.remove(); this.seats.delete(id); }
    const taken = new Set([...this.seats.values()].map((s) => s.seat));
    let joined = false;
    for (const p of list) {
      const cfg = p.av || auto(p.id), key = JSON.stringify(cfg);
      let s = this.seats.get(p.id);
      if (!s) {
        let seat = 0;
        while (taken.has(seat)) seat++;
        taken.add(seat);
        const av = new Avatar();
        av.set(cfg);
        av.sit();
        this.scene.add(av.root);
        s = { av, seat, key, el: this.label(''), born: first || this.still ? -1 : performance.now(), ph: Math.random() * 6 };
        this.seats.set(p.id, s);
        joined = true;
      } else if (s.key !== key) {
        s.av.set(cfg);
        s.key = key;
      }
      s.el.textContent = p.name || '';
      s.el.classList.toggle('me', !!p.me);
    }
    if ([...this.seats.values()].some((s) => s.seat >= this.seatPos.length)) {   // fewer rows now: close the gaps
      [...this.seats.values()].sort((a, b) => a.seat - b.seat).forEach((s, i) => { s.seat = i; });
    }
    for (const s of this.seats.values()) {
      const sp = this.seatPos[s.seat];
      s.av.root.position.set(sp.x, s.av.drop, sp.z);
    }
    const T = this.tpos, cam = this.cam.position;
    const toCam = new Vector3(cam.x - T.x, 0, cam.z - T.z).normalize(), toClass = new Vector3(0.3 - T.x, 0, this.dim.z1 - 1.4 - T.z).normalize();
    const f = toCam.multiplyScalar(0.62).add(toClass.multiplyScalar(0.38));
    this.teacher.av.root.position.set(T.x, 0, T.z);
    this.teacher.av.root.rotation.y = Math.atan2(f.x, f.z);
    if (joined && !first && !this.still) this.waveAt = performance.now();
    this.more = (d.students || []).length - list.length;
    this.place();
    this.draw();
    this.start();
  }

  label(cls) {
    const el = document.createElement('span');
    el.className = 'cls-n' + (cls ? ' ' + cls : '');
    this.labels.appendChild(el);
    return el;
  }

  // Name labels sit above the heads; the camera does not move, so they are placed only after a change.
  place() {
    if (!this.teacher || !this.w) return;
    const at = (el, x, y, z, below) => {
      const q = new Vector3(x, y, z).project(this.cam);
      el.style.transform = `translate(${((q.x + 1) / 2) * this.w}px,${((1 - q.y) / 2) * this.h}px) translate(-50%,${below ? '6px' : '-100%'})`;
    };
    at(this.teacher.el, this.tpos.x, 0, this.tpos.z + 0.12, true);     // a name plate on the floor, clear of the board
    this.labels.classList.toggle('dense', this.seats.size > 8);
    for (const s of this.seats.values()) { const p = this.seatPos[s.seat]; at(s.el, p.x, 0.96, p.z + 0.02); }
    let m = this.labels.querySelector('.cls-more');
    if (this.more > 0) {
      if (!m) { m = document.createElement('span'); m.className = 'cls-more'; this.labels.appendChild(m); }
      m.textContent = `+${this.more} öğrenci`;
    } else if (m) m.remove();
  }

  frame(now) {
    if (!this.teacher || !this.w) return;
    const t = (now - this.t0) / 1000;
    const T = this.teacher.av;
    if (!this.still) {
      T.idle(t);
      const wt = this.waveAt ? (now - this.waveAt) / 1000 : 9;
      if (wt < 2.2) T.wave(Math.min(1, wt / 0.3, (2.2 - wt) / 0.4), t);
      for (const s of this.seats.values()) {
        s.av.idle(t * 0.8 + s.ph);
        if (s.born > 0) {
          const k = Math.min(1, (now - s.born) / 450), e = 1 + 2.7 * Math.pow(k - 1, 3) + 1.7 * Math.pow(k - 1, 2);
          s.av.root.scale.setScalar(Math.max(0.001, e));
          s.el.style.opacity = k;
          if (k >= 1) s.born = -1;
        }
      }
    }
    this.renderer.render(this.scene, this.cam);
  }

  draw() { if (this.teacher && this.w) this.frame(performance.now()); }

  // Draws while the lobby is on screen; a canvas that has left the page frees everything.
  // With reduced motion the loop only watches for the canvas leaving the page; frames come from updates.
  start() {
    if (this.running) return;
    this.running = true;
    const loop = (now) => {
      if (!this.running) return;
      if (!this.canvas.isConnected) { this.dispose(); return; }
      // 30 fps while someone pops in or the teacher waves, 10 fps for the slow idle sway (saves battery)
      const busy = (this.waveAt && now - this.waveAt < 2300) || [...this.seats.values()].some((x) => x.born > 0);
      if (!this.still && now - this.last > (busy ? 30 : 95)) { this.last = now; this.frame(now); }
      requestAnimationFrame(loop);
    };
    requestAnimationFrame(loop);
  }

  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    this.running = false;
    if (this.ro) this.ro.disconnect();
    for (const s of this.seats.values()) s.av.dispose();
    if (this.teacher) this.teacher.av.dispose();
    this.scene.traverse((o) => { if (o.isMesh) o.geometry.dispose(); });
    for (const x of [this.floorT, this.boardT, this.bannerT, this.blobT, this.solidMat, this.glowMat, this.blobMat,
      this.floor.material, this.board.material, this.banner.material]) x.dispose();
    this.renderer.dispose();
    this.renderer.forceContextLoss();
  }
}

function esc(s) { return String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]); }

const ARU3D = { ready, OPTIONS, DEFAULT, HAIRS, FITS, normalize, auto, Stage, Classroom, Home, HOME_CAM, HOME_BOX, thumbs, portrait, version: 3 };
window.ARU3D = ARU3D;
export default ARU3D;
