param(
  [Parameter(Mandatory=$true)][string]$Video,
  [Parameter(Mandatory=$true)][string]$Audio,
  [Parameter(Mandatory=$true)][string]$Output,
  [double]$Offset = 0,
  [string]$FFmpeg = "ffmpeg.exe"
)
$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Video -PathType Leaf) -or !(Test-Path -LiteralPath $Audio -PathType Leaf)) { throw 'Input file missing' }
if (Test-Path -LiteralPath $Output) { throw 'Output already exists; choose a different name' }
$ext = [IO.Path]::GetExtension($Output).ToLowerInvariant()
if ($ext -notin @('.mp4','.mkv')) { throw 'Use an .mp4 or .mkv output' }
if ([IO.Path]::GetExtension($Video).ToLowerInvariant() -eq '.mkv' -and $ext -eq '.mp4') { throw 'For the FFV1 preset use MKV output' }
$offsetString = $Offset.ToString([Globalization.CultureInfo]::InvariantCulture)
$argsList = @('-hide_banner','-n','-i',$Video,'-itsoffset',$offsetString,'-i',$Audio,'-map','0:v:0','-map','1:a:0','-c:v','copy','-af','apad','-shortest')
if ($ext -eq '.mkv') { $argsList += @('-c:a','flac') } else { $argsList += @('-c:a','aac','-b:a','320k','-movflags','+faststart') }
$argsList += $Output
& $FFmpeg @argsList
if ($LASTEXITCODE -ne 0) { throw "FFmpeg failed: $LASTEXITCODE" }
