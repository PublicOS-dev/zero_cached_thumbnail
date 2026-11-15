Pod::Spec.new do |s|
  s.name             = 'zero_cached_thumbnail'
  s.version          = '0.1.0'
  s.summary          = 'Cross-platform video-thumbnail Flutter plugin.'
  s.description      = <<-DESC
Native video-thumbnail extraction with an on-disk JPEG cache.
                       DESC
  s.homepage         = 'https://github.com/PublicOS-dev/zero_cached_thumbnail'
  s.license          = { :file => '../LICENSE' }
  s.author           = { 'zero_cached_thumbnail contributors' => 'noreply@example.com' }
  s.source           = { :path => '.' }
  s.source_files     = 'Classes/**/*'
  s.dependency 'FlutterMacOS'
  s.platform = :osx, '10.13'
  s.pod_target_xcconfig = { 'DEFINES_MODULE' => 'YES' }
  s.swift_version = '5.0'
end
