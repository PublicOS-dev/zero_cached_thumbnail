import 'dart:typed_data';

import 'package:flutter/material.dart';

import 'thumbnail_source.dart';
import 'zero_cached_thumbnail.dart';

/// Convenience widget that renders a thumbnail for [source]. Shows
/// [placeholder] while decoding and [errorBuilder] on failure (e.g. on
/// unsupported platforms).
class ZeroCachedThumbnailWidget extends StatefulWidget {
  final ThumbnailSource source;
  final int timeMs;
  final int maxWidth;
  final int maxHeight;
  final int quality;
  final double? width;
  final double? height;
  final BoxFit fit;
  final Alignment alignment;
  final WidgetBuilder? placeholder;
  final Widget Function(BuildContext, Object error)? errorBuilder;

  const ZeroCachedThumbnailWidget({
    super.key,
    required this.source,
    this.timeMs = 0,
    this.maxWidth = 256,
    this.maxHeight = 256,
    this.quality = 80,
    this.width,
    this.height,
    this.fit = BoxFit.cover,
    this.alignment = Alignment.center,
    this.placeholder,
    this.errorBuilder,
  });

  @override
  State<ZeroCachedThumbnailWidget> createState() =>
      _ZeroCachedThumbnailWidgetState();
}

class _ZeroCachedThumbnailWidgetState extends State<ZeroCachedThumbnailWidget> {
  Uint8List? _bytes;
  Object? _error;

  @override
  void initState() {
    super.initState();
    _load();
  }

  @override
  void didUpdateWidget(covariant ZeroCachedThumbnailWidget old) {
    super.didUpdateWidget(old);
    if (old.source != widget.source ||
        old.timeMs != widget.timeMs ||
        old.maxWidth != widget.maxWidth ||
        old.maxHeight != widget.maxHeight ||
        old.quality != widget.quality) {
      _bytes = null;
      _error = null;
      _load();
    }
  }

  Future<void> _load() async {
    try {
      final result = await ZeroCachedThumbnail.bytes(
        widget.source,
        timeMs: widget.timeMs,
        maxWidth: widget.maxWidth,
        maxHeight: widget.maxHeight,
        quality: widget.quality,
      );
      if (mounted) setState(() => _bytes = result);
    } catch (e) {
      if (mounted) setState(() => _error = e);
    }
  }

  @override
  Widget build(BuildContext context) {
    if (_error != null) {
      return widget.errorBuilder?.call(context, _error!) ??
          const SizedBox.shrink();
    }
    if (_bytes == null) {
      return widget.placeholder?.call(context) ?? const SizedBox.shrink();
    }
    return Image.memory(
      _bytes!,
      width: widget.width,
      height: widget.height,
      fit: widget.fit,
      alignment: widget.alignment,
      gaplessPlayback: true,
    );
  }
}
