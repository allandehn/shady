cmake_minimum_required(VERSION 3.21)
project(shady VERSION 0.3.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# User shaders are compiled at runtime by Qt's `qsb` tool (qt6-shadertools),
# run as a separate process, so the app never links glslang.
find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Quick Network LinguistTools ShaderTools)
# Stay on public Qt APIs only. Linking GuiPrivate (rhi/qrhi.h, rhi/qshader.h)
# ties the binary to one Qt build, so a minor-version bump can crash it.
qt_standard_project_setup(REQUIRES 6.6)
qt_policy(SET QTP0004 NEW)

qt_add_executable(shady
  src/main.cpp
  src/toml.h src/toml.cpp
  src/compiler.h src/compiler.cpp
  src/library.h src/library.cpp
  src/theme.h src/theme.cpp
  src/selftest.h src/selftest.cpp
  src/textures.h src/textures.cpp
  src/glslhighlighter.h src/glslhighlighter.cpp
  src/indent.h src/indent.cpp
  src/updates.h src/updates.cpp
  src/framemeter.h
)
target_compile_definitions(shady PRIVATE SHADY_VERSION="${PROJECT_VERSION}")

qt_add_qml_module(shady
  URI Shady
  VERSION 1.0
  QML_FILES
    qml/Main.qml qml/ShaderList.qml qml/ShaderCard.qml qml/Viewer.qml
    qml/ShaderView.qml qml/Label.qml qml/Hint.qml qml/EmptyState.qml qml/Hatch.qml qml/Tip.qml
    qml/Button.qml qml/Confirm.qml qml/Menu.qml qml/KeySheet.qml qml/SettingsSheet.qml
    qml/Editor.qml qml/Field.qml qml/Channel.qml qml/ChannelPicker.qml qml/Benchmark.qml qml/LivelyMaker.qml qml/Icon.qml
    qml/CornerMask.qml qml/CodeScrollBar.qml
)

# Bytecode only, no AOT C++. qmlcachegen's AOT C++ pulls QQmlPrivate symbols
# versioned Qt_6_PRIVATE_API, which can crash after a Qt minor-version bump.
# The bytecode stays in the binary, so a first launch does not compile QML from source.
set_target_properties(shady PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")

qt_add_resources(shady "examples"
  PREFIX "/"
  FILES
    examples/northern-veil.glsl examples/plasma-drift.glsl
    examples/cell-garden.glsl examples/warp-tunnel.glsl
    examples/crouwel-new-alphabet.glsl examples/pixel-arcade.glsl
    examples/rain-rings-on-a-pond.glsl examples/river-riffle-over-cobbles.glsl
    examples/deep-water-swell.glsl examples/kelvin-ship-wake.glsl
    examples/shoreline-swash.glsl examples/shore-break.glsl
    examples/fish-scales.glsl examples/beetle-wing-cases.glsl
    examples/butterfly-wing-scales.glsl examples/labradorite.glsl
    examples/star-sapphire.glsl examples/quartz-geode.glsl
    examples/bismuth-hopper-crystal.glsl examples/stress-fringes.glsl
    examples/calcite-double-imaging.glsl examples/translucent-watermark.glsl
)
# The 0.2.0 Crouwel source, for the example-update self-test.
qt_add_resources(shady "selftest_fixtures"
  PREFIX "/selftest" BASE "tests/fixtures"
  FILES tests/fixtures/crouwel-0.2.0.glsl
        tests/fixtures/crt/pixel-sprite.glsl tests/fixtures/crt/smooth-gradient.glsl
)

# English is in the source; Danish ships from the start (i18n/update.sh).
qt_add_lrelease(shady TS_FILES i18n/shady_da.ts QM_FILES_OUTPUT_VARIABLE shady_qm)
# Pre-baked soft shadow for the grid's card lift (only its opacity animates).
# Optional CRT finishing pass (config `crt`), built to .qsb at build time.
qt_add_shaders(shady "crt_shader" PREFIX "/" FILES shaders/crt.frag)
qt_add_resources(shady "img" PREFIX "/img" BASE data/img FILES data/img/card-shadow.png)
# Empty-state sunglasses (square at R = 0, rounded at R > 0); the QML draws
# the same paths so the theme colour applies, the SVGs are the source.
qt_add_resources(shady "shades" PREFIX "/shades" BASE data FILES data/empty-shades-t8.svg data/empty-shades-rounded-t8.svg)
qt_add_resources(shady "appicon" PREFIX "/icons" BASE data/icons/hicolor FILES
    data/icons/hicolor/shady-16.png data/icons/hicolor/shady-24.png data/icons/hicolor/shady-32.png
    data/icons/hicolor/shady-48.png data/icons/hicolor/shady-64.png data/icons/hicolor/shady-128.png
    data/icons/hicolor/shady-256.png)
qt_add_resources(shady "translations" PREFIX "/i18n" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${shady_qm})

target_link_libraries(shady PRIVATE Qt6::Core Qt6::Gui Qt6::Quick Qt6::Network)
target_include_directories(shady PRIVATE src)
include(GNUInstallDirs)
install(TARGETS shady RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/linux/shady.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# App icon "hybrid8": hand-tuned PNGs (16-32 are pixel art, never rasterised
# from the SVG) plus the SVG for scalable. data/icons/tile/ is kept, not installed.
set(SHADY_ICON_SIZES 16 24 32 48 64 128 256 512)
foreach(n ${SHADY_ICON_SIZES})
    install(FILES data/icons/hicolor/shady-${n}.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${n}x${n}/apps RENAME shady.png)
endforeach()
install(FILES data/icons/hicolor/shady.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/shady)
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/shady)
# Notices for the bundled GLSL Studies examples (the shaders themselves are in the binary).
install(FILES
    examples/glsl-studies/LICENSE
    examples/glsl-studies/THIRD_PARTY_NOTICES.md
    examples/glsl-studies/README.md
  DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/shady/glsl-studies)
