package dev.ocha;

import androidx.core.content.FileProvider;

/** Keep the updater's narrow cache path separate from Godot's provider. */
public final class UpdateProvider extends FileProvider {}
