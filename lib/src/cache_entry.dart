class CacheEntry {
  final String key;
  final String path;
  final int size;
  DateTime lastAccessed;

  CacheEntry({
    required this.key,
    required this.path,
    this.size = 0,
    DateTime? lastAccessed,
  }) : lastAccessed = lastAccessed ?? DateTime.now();

  Map<String, dynamic> toJson() => {
        'key': key,
        'path': path,
        'size': size,
        'lastAccessed': lastAccessed.millisecondsSinceEpoch,
      };

  factory CacheEntry.fromJson(Map<String, dynamic> json) => CacheEntry(
        key: json['key'] as String,
        path: json['path'] as String,
        size: json['size'] as int? ?? 0,
        lastAccessed: json['lastAccessed'] != null
            ? DateTime.fromMillisecondsSinceEpoch(json['lastAccessed'] as int)
            : DateTime.now(),
      );
}
