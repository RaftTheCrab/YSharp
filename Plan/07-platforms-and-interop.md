# Platforms

`ysharp build --target windows|android|linux|macos`, with one Y# install that bundles or fetches what it needs.

| Output | Needs | Limits | When |
| --- | --- | --- | --- |
| Windows .exe | Windows format and libraries | Signing needs a certificate | v1 (first) |
| Android .apk | ARM64 code, packaging, signing | Developer registration rules apply | v1 (second) |
| Linux | Linux format, C library | Packaging differs by distribution | v3 |
| macOS .app in .dmg | Mac format, bundle, disk image | Paid account for notarization; Apple SDK terms | v3 |

Y# builds and signs the app with the maker's own key where required. Uploads, accounts, fees and approval are the app maker's job. Phone apps may need UI changes for touch and small screens.

# Other languages
| Language | How | Difficulty | When |
| --- | --- | --- | --- |
| C | `import c "file.h"` | Moderate | v1 |
| Kotlin/Java (JVM) | Generated JNI glue | Hard | v2 or later |
| Kotlin/Native | Through C functions | Moderate | v2 or later |
| C++ | Through C wrappers | Very hard directly | v2 or later |

The other language's runtime or libraries must still be present.
