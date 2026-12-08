# Arugame chibi character: reference analysis and production brief

Workflow: blender-director → chibi-style → character-artist → hair-groom → materials → export-pipeline
(the Blender skills pack, run headless with bpy 5.3 instead of Blender MCP), then three.js skills for the app side.

## Reference analysis (user's "Karakter Özelleştirme" mock-up)

**Subject:** stylized chibi boy, front view, hero of a character-creator screen. About 3.3 heads tall:
head + hair 33 %, torso (hoodie) 29 %, legs + shoes 38 %. Head with hair is wider than the shoulders.

**Silhouette:** big round head with a voluminous messy fringe; boxy hoodie with a lying hood; wide cargo
trousers stacked at the ankle; chunky white sneakers. Arms hang close to the body, slightly bent.

**Face:** large dark-brown eyes (tall ovals, thick dark upper lid, two white highlights), short thick
brows, tiny nose, small mouth, ears visible below the side hair.

**Camera:** front, chest height, ~40 mm feel, slight top-down onto the platform; figure fills ~75 % of
the preview height.

**Lighting:** dark navy studio; soft key from front-left-top; cool blue rim from behind; blue glow from
the platform ring; soft contact shadow.

**Palette (sampled by eye):**

| Role | Hex |
|---|---|
| Background navy | #0b1220 → #13203a |
| Platform ring glow | #3d8bff |
| Hoodie black | #17171b (highlight #2c2c33) |
| Cargo black | #1b1b1f |
| Sneaker white / sole | #f2f2f0 / #d9d9d6 |
| Skin (light) | #f3cdb0 |
| Hair black | #141414 |
| Iris dark brown | #4a2d1c |

**Materials:** matte cotton (roughness ~0.85), satin skin (~0.55), semi-gloss hair (~0.45),
rubber soles (~0.7), glossy eyes (highlights emissive).

**Must-have features:** big eyes with highlights, messy fringe, hood + drawstrings + kangaroo pocket,
white tee collar at the neck, cargo side pockets, stacked trouser hems, chunky sneakers, glowing ring.

## Production brief

- **Type:** modular chibi character (one rig, swappable hair and outfit meshes).
- **Target:** three.js r186 (WebGL 2) inside the iOS app's WKWebView; also many characters in a classroom.
- **Budget:** one assembled character ≤ ~30 k triangles (mobile hero); whole GLB with every variant
  ≤ ~1 MB after meshopt compression. No textures: flat PBR materials plus baked per-vertex AO (COLOR_0).
- **Scale/axes:** 1 unit = 1 m, character ~1.0 m tall, pivot on the floor between the feet,
  Blender −Y forward / Z up → glTF +Z forward / Y up.
- **Rig:** hips, spine, chest, neck, head, upper_arm/forearm/hand ×2, thigh/shin/foot ×2.
  Every mesh is skinned (rigid parts weighted 100 % to one bone) so poses (idle, sit, wave)
  are set from three.js.
- **Swappable parts (node names):** `Hair_<style>`, `Top_<type>*`, `Bottom_<type>*`, `Shoes_*`,
  `Skin_arms`, `Skin_legs`, `Face_lashes`, `Face_blush`.
- **Recolourable materials:** Skin, Hair, Iris, Top, TopTrim, Bottom, Shoe, Sole, Sock, Under.
- **Export:** GLB, Y up, modifiers applied, vertex colours (AO), skins, no animations, no UVs.
