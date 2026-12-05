# Credits

- **sang765 and LeviBatone contributors** — original project and direct fork base:
  https://github.com/sang765/levibatone
- **cabaletta and Baritone contributors** — navigation model, movement costs and
  behavior used by the base: https://github.com/cabaletta/baritone
- **miked06 and baritone-bedrock contributors** — reference for checking inventory
  and tool selection before executing a mining action.
  https://github.com/miked06/baritone-bedrock/tree/da423f44a8286601ffad11416fd2c2cc9592bc24
- **QYCottage, RadiantByte and BedrockTools contributors** — SDK, offsets and signature
  references used by the base: https://github.com/QYCottage/BedrockTools
- **LiteLDev/preloader-android and the LeviLauncher community** — native loading
  infrastructure: https://github.com/LiteLDev/preloader-android
- **Adris Jautakas, gaucho-matrero and AltoClef contributors** — inspiration for resource goals,
  task dependencies and workstation reuse. LeviClef is not a complete port:
  https://github.com/gaucho-matrero/altoclef
- **fmt and EnTT** — build dependencies:
  https://github.com/fmtlib/fmt and https://github.com/skypjack/entt
- **REA / REA-ReverseEngineerAndroid** — reference consulted during reverse
  engineering research. The REA tool itself was not executed in this work:
  https://github.com/Hubupup/REA-ReverseEngineerAndroid
- **LeviLamina / LiteLDev** — reference declarations for screen controllers,
  `ActorType` and `ui::DirtyFlag` consulted during ABI validation:
  https://github.com/LiteLDev/LeviLamina
- **@jayffc** — fork maintenance, integration and Android/Termux device testing,
  with AI-assisted development: https://github.com/jayffc

This file complements the original attribution in NOTICE. It does not transfer
ownership or authorship of the original code or referenced projects to the fork
maintainer. Proprietary resources do not become LGPL merely because they appear
in or are used with a project. Preserve the applicable upstream and third-party
licenses when distributing changes.

Native actor-query result ownership was adapted from BedrockTools commit
`cc577aa0c167c3b4bf8fa315214865cc64ad2c7c`. Its MIT notice is retained in
`third_party/bedrocktools/LICENSE` and included in development packages.

AltoClef commit `af22e3bc2f03dde45da703f5f7535baae18ea486` was consulted for
`BeatMinecraft2Task`, `ConstructNetherPortalObsidianTask`, `FoodChain` and
`LocateStrongholdCoordinatesTask`. The dimension-dependent preparation goals,
portal frame plan and avoiding workstation interaction while eating were adapted
for this native Bedrock implementation. Its MIT notice is retained in
`third_party/altoclef/LICENSE` and packages. The Java task system, stronghold
triangulation and dragon combat controller have not been ported.
