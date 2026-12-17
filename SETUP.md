# Silver Palace Mod — file map

## settings.gradle
```gradle
pluginManagement { repositories { google(); mavenCentral(); gradlePluginPortal() } }
dependencyResolutionManagement {
    repositories { google(); mavenCentral(); maven { url 'https://api.xposed.info/' } }
}
rootProject.name = "SilverPalaceMod"
include ':app'
