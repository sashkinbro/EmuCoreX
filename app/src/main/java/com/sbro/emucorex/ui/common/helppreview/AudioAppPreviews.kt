package com.sbro.emucorex.ui.common.helppreview

/**
 * Help previews for: Audio, plus app-level options (library, covers, folders, orientation, screen and
 * dialogs, customization, network hub entry and the Pro profile). The drawers live in the
 * AudioAppPreviews*.kt files: Kit (shared drawing), Audio, Game (in-game options) and Library.
 */
internal val audioAppPreviews: List<Pair<Int, CustomPreview>> by lazy {
    audioAppAudioEntries + audioAppGameEntries + audioAppLibraryEntries
}
