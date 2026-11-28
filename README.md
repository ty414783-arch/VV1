# VV // NYAVADA — WHAT THE FUCK IS THIS?

Listen up, motherfucker. **VV** (codename **NYAVADA**) is not some sanitized, plastic-ass AAA racing game with invisible walls, rubber-banding AI cops, and 400 glowing HUD icons holding your hand like you're five.

**NYAVADA** is **116.7 × 78.8 kilometers** of raw, unforgiving, real-world Nevada Basin & Range baked straight into **Unreal Engine 5.8 C++** — built for one thing and one thing only: dropping you onto empty desert blacktop with a twin-charged AWD supercar and zero bullshit.

---

## WHY "NYAVADA"?

Because this ain't Las Vegas tourist brochure Nevada. This is **Nyavada**:
- **Zero fucking traffic.** Nobody cutting you off, nobody spawning around corners. Just you, dead silence, and heat shimmer.
- **Zero highway signs. Zero reflector sticks.** No giant green boxes or `SPEED LIMIT 70` nanny garbage cluttering your windshield. You know how fast you're going when the desert floor blurs underneath you.
- **Lonely dead-end spurs to nowhere.** Six real-ass desert spur roads (`Spring Valley Spur`, `Black Rock Playa Spur`, `Groom Lake Desert Spur`, `Lunar Crater Spur`, `Smoky Valley Playa`, `Amargosa Dune Spur`) that peel off the main highways and literally dump your ass into flat alkali salt flats and middle-of-nowhere desert.

---

## THE TECH THAT RUNS THIS BEAST

Every single meter of **NYAVADA** is built from custom C++ streaming & offline geo-baking — no bloated UE Landscape actors choking your VRAM:

1. **Real Elevation & Satellite Data (`QUADS = 64`, 4m Mesh Precision)**
   - Baked from real Terrarium DEM (`z=9` statewide + `z=10` high-res corridors over Wheeler Peak / US-50 / Red Rock) and satellite imagery into `80` streamed `.vvb` block archives (`456 × 308` tiles of `256 m`) plus a `1217 × 823` `overview.vvo` horizon mesh.
   - Multi-octave ridged erosion (`mountain_ridges`) carves razor-sharp arroyos, jagged crests, and steep ranges up to `322 m` UE height — reinforced on steep high slopes (`>= 62 m`, slope `>= 0.36`, far from asphalt) with deeply embedded 3D granite & basalt cliff outcrops.
   - Custom `M_VV_NevadaTerrain` shader: fine windblown desert grit close up (zero oversized cobblestone bullshit), triplanar stratified mountain rock, snow-dusted summits, and procedural sagebrush stipple blending past `180 m` so the desert doesn't turn into a bald pancake at the horizon.

2. **64 Snapped Highways & Endless Powerlines**
   - Extracted from real Nevada OpenStreetMap routes (`I-80`, `I-15`, `US-50` *The Loneliest Road in America*, `US-6`, `US-93`, `US-95`, `US-395`, `SR-375` *Extraterrestrial Highway*, `SR-376`, `SR-318`, `SR-278`, `CA-190`, etc.).
   - Parallel divided carriageways collapsed cleanly into crisp 2-lane dark charcoal blacktop, with cross-highway endpoint snapping so feeder roads don't terminate in random gravel gaps.
   - Creosote wooden utility poles (`72 m` spacing, `35+ m` off the asphalt) carrying **4 continuous parabolic catenary powerlines** synchronized across tile borders so wires never snap between streaming chunks.

3. **300+ KM/H Supercar & Soft-Body Consequences**
   - `AVVTundraPawn` tuned with `SpeedLimitCms = 308 / 0.036`, `1380` max torque, `3.25` final drive, 6-speed close-ratio gearbox (`8000 RPM` redline), `38/62` AWD split, and speed-sensitive steering all the way past **300 km/h**.
   - Fuck up a crest at 280 km/h and hit a canyon wall? Soft-body BeamNG-style chassis deformation, spiderweb glass cracks, sparks, and detachable hood/bumpers/doors/wing/wheels remind you physics doesn't forgive stupidity.

4. **Ruthless 20-Minute Day/Night Cycle (`[N]` to Force Fate)**
   - Starts in crisp late-afternoon Nevada sun (`15:15`) casting sharp shadows across Spring Valley toward Wheeler Peak, rolling slowly across a 20-minute cycle into blood-orange sunset and **pitch-black starlit desert midnight**.
   - At night, `DirectionalLight` drops to `0.0`, `SkyLight` crushes to `0.004`, Eye Adaptation is clamped so UE5 doesn't fake-brighten the dark into grey soup, and `M_VV_NevadaStarDome` lights up above unlit black ridges.
   - Your only lifeline is your car's **420,000-intensity LED high-beams** cutting `360 m` down dark asphalt.

5. **2+ KM Sagebrush Draw Distance & Topographic `[M]` Map**
   - Tuned `VVFloraStreaming` & `VVPerf` (`foliage.MinimumScreenSize` dropped to `0.001` even on `Low`) so Great Basin sagebrush, rabbitbrush, and golden bunchgrass stretch `2.0–2.2 km` out around you before handing off to horizon stipple.
   - Full `navigation.vvm` (`3013` road segments + `16` iconic Nevada landmarks) powers both the live corner minimap and full-screen `[M]` topographic map.

---

## CONTROLS (NO TUTORIAL POPUPS, FIGURE IT OUT)

- **On Foot:** `WASD` walk · `Shift` sprint · `RMB` look · `E` get in the car
- **Driving:** `W / S` throttle / reverse · `A / D` steer · `Space` drift/handbrake · `W+S` burnout · `V` camera (`Chase / Hood / Interior`) · `R` repair · `H` horn
- **World:** `N` cycle `Day → Sunset → Pitch-Black Night` · `M` full Nyavada map · `1–5` graphics preset · `Esc` menu

---

## DOWNLOAD // PLAYABLE WIN64 BUILD

- **Download Page:** [https://vv.thegrapht.org/](https://vv.thegrapht.org/)
- Direct links (download **all 4 parts**, extract into the **same folder**, and launch **`VV.exe`** — Windows 10/11 x64, DirectX 12):
  - [Part 1 — Game & Engine (1.64 GB)](https://vv.thegrapht.org/VV-Nyavada-V5-Part1-Game.zip)
  - [Part 2 — Nevada Geo Pack 1 (1.74 GB)](https://vv.thegrapht.org/VV-Nyavada-V5-Part2-Geo.zip)
  - [Part 3 — Nevada Geo Pack 2 (1.73 GB)](https://vv.thegrapht.org/VV-Nyavada-V5-Part3-Geo.zip)
  - [Part 4 — Nevada Geo Pack 3 (1.75 GB)](https://vv.thegrapht.org/VV-Nyavada-V5-Part4-Geo.zip)

---

> [!WARNING]
> **RAW-ASS EARLY BUILD:** This shit is raw, experimental, and actively being hacked on. Expect rough edges, weird terrain seams, and physics chaos — **NYAVADA is going to keep getting polished, tuned, and expanded** until it's lethal.

---

**VV // NYAVADA** — *pure C++, real Nevada dirt, 300 km/h, zero signs, zero traffic, pitch-black nights. Drive till the road runs out.*
