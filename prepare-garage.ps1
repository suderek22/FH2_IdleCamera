param(
    [Parameter(Mandatory = $true)]
    [string]$GameMount
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = Join-Path (Resolve-Path -LiteralPath $GameMount).Path 'media\Cinematics.zip'
$zip = [IO.Compression.ZipFile]::OpenRead($archive)
try {
    $entry = $zip.GetEntry('Global/Autoshow/autoshow_cameras_01.xml')
    if (-not $entry -or $entry.Length -gt 4MB) {
        throw 'Expected garage cinematic is missing or unexpectedly large.'
    }
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.DtdProcessing = [Xml.DtdProcessing]::Prohibit
    $settings.XmlResolver = $null
    $settings.MaxCharactersInDocument = 4MB
    $stream = $entry.Open()
    try {
        $reader = [Xml.XmlReader]::Create($stream, $settings)
        try {
            $document = [Xml.XmlDocument]::new()
            $document.XmlResolver = $null
            $document.Load($reader)
        } finally {
            $reader.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
} finally {
    $zip.Dispose()
}

$cinematic = $document.DocumentElement
$group = $cinematic.SelectSingleNode('Scene/Group')
$timeline = $cinematic.SelectSingleNode('Timeline')
if ($cinematic.LocalName -ne 'Cinematic' -or -not $group -or -not $timeline) {
    throw 'Unexpected garage cinematic structure.'
}
$cinematic.SetAttribute('name', 'IdleCameraGarage')
$timeline.SetAttribute('looping', 'true')
$allowed = @{}
$removedObjects = 0
foreach ($node in @($group.ChildNodes)) {
    if ($node.NodeType -ne [Xml.XmlNodeType]::Element) { continue }
    if ($node.LocalName -notin @('Camera', 'TargetObject', 'Director')) {
        $null = $group.RemoveChild($node)
        $removedObjects++
        continue
    }
    $allowed[$node.GetAttribute('name')] = $node.LocalName
    if ($node.LocalName -eq 'Director') {
        foreach ($attribute in @($node.Attributes)) {
            if ($attribute.LocalName -notin @('name', 'CurrentCamera')) {
                $null = $node.Attributes.Remove($attribute)
            }
        }
    }
}

$removedTracks = 0
foreach ($track in @($timeline.SelectNodes('Track'))) {
    $path = $track.GetAttribute('path')
    $parts = $path.Split('.')
    if ($parts.Length -ne 3 -or $parts[0] -ne $group.GetAttribute('name')) {
        throw "Unexpected animation track path: $path"
    }
    if (-not $allowed.ContainsKey($parts[1]) -or
        ($allowed[$parts[1]] -eq 'Director' -and $parts[2] -ne 'CurrentCamera')) {
        $null = $timeline.RemoveChild($track)
        $removedTracks++
    }
}

$retargeted = 0
foreach ($node in $cinematic.SelectNodes('.//*[@space]')) {
    $space = $node.GetAttribute('space')
    if ($space.StartsWith('car:ui1:', [StringComparison]::Ordinal)) {
        $node.SetAttribute('space', $space.Replace('car:ui1:', 'car:player1:'))
        $retargeted++
    } elseif ($space.StartsWith('car:', [StringComparison]::Ordinal)) {
        throw "Unexpected car binding: $space"
    }
}
$cuts = @($timeline.SelectNodes("Track[@path='SceneRoot.ForzaDirector001.CurrentCamera']/Key"))
if ($cuts.Count -ne 12 -or $retargeted -ne 26 -or
    $group.SelectNodes('Camera').Count -ne 13 -or
    $group.SelectNodes('TargetObject').Count -ne 13 -or
    $timeline.SelectNodes('Track').Count -ne 92 -or
    $timeline.GetAttribute('duration') -ne '71.2' -or
    $removedObjects -ne 2 -or $removedTracks -ne 2 -or
    $cinematic.SelectNodes('.//CarProxy | .//AudioEvent').Count -ne 0) {
    throw 'Camera-only garage validation failed.'
}
foreach ($cut in $cuts) {
    if ($allowed[$cut.GetAttribute('value')] -ne 'Camera') {
        throw "Camera cut refers to a missing camera: $($cut.GetAttribute('value'))"
    }
}

$directory = Join-Path $PSScriptRoot 'dist\garage'
$null = New-Item -ItemType Directory -Path $directory -Force
$output = Join-Path $directory 'IdleCameraGarage.xml'
$writerSettings = [Xml.XmlWriterSettings]::new()
$writerSettings.Encoding = [Text.UTF8Encoding]::new($false)
$writerSettings.Indent = $true
$writer = [Xml.XmlWriter]::Create($output, $writerSettings)
try {
    $document.Save($writer)
} finally {
    $writer.Dispose()
}
foreach ($file in @('entities_offline_freeroam.xml', 'entities_offline_freeroam_island.xml')) {
    $existing = Join-Path (Resolve-Path -LiteralPath $GameMount).Path ("mediaoverride\EntityModel\" + $file)
    $previous = Join-Path $directory $file
    if ((Test-Path -LiteralPath $existing) -and
        (-not (Test-Path -LiteralPath $previous) -or
         (Get-FileHash -LiteralPath $existing).Hash -ne (Get-FileHash -LiteralPath $previous).Hash)) {
        throw "An existing entity override must be reviewed before preparing garage assets: $existing"
    }
    $zip = [IO.Compression.ZipFile]::OpenRead(
        (Join-Path (Resolve-Path -LiteralPath $GameMount).Path 'media\EntityModel.zip'))
    try {
        $entry = $zip.GetEntry($file)
        if (-not $entry -or $entry.Length -gt 4MB) { throw "Missing or oversized entity source: $file" }
        $stream = $entry.Open()
        try {
            $reader = [Xml.XmlReader]::Create($stream, $settings)
            try {
                $entities = [Xml.XmlDocument]::new()
                $entities.XmlResolver = $null
                $entities.Load($reader)
            } finally { $reader.Dispose() }
        } finally { $stream.Dispose() }
    } finally { $zip.Dispose() }
    if ($entities.DocumentElement.LocalName -ne 'entity_group' -or
        $entities.DocumentElement.GetAttribute('id') -ne 'track_route' -or
        $entities.SelectSingleNode("//entity[@id='idlecamera_cinematic']")) {
        throw "Unexpected or already modified entity group: $file"
    }
    $entity = $entities.CreateElement('entity')
    $entity.SetAttribute('id', 'idlecamera_cinematic')
    $component = $entities.CreateElement('component')
    $component.SetAttribute('type', 'CutsceneComponent')
    $component.SetAttribute('id', 'camera')
    foreach ($pair in @(
        @('FileName', 'IdleCamera\IdleCameraGarage.xml'),
        @('SetGridIndex', 'false')
    )) {
        $property = $entities.CreateElement('property')
        $property.SetAttribute('id', $pair[0])
        $property.SetAttribute('value', $pair[1])
        $null = $component.AppendChild($property)
    }
    $null = $entity.AppendChild($component)
    $null = $entities.DocumentElement.AppendChild($entity)
    $writer = [Xml.XmlWriter]::Create((Join-Path $directory $file), $writerSettings)
    try { $entities.Save($writer) } finally { $writer.Dispose() }
}
Write-Host "Prepared: $output"
Write-Host "$($cuts.Count) original cuts; $retargeted player bindings; $removedObjects non-camera objects and $removedTracks non-camera tracks removed."
Write-Host 'Prepared dedicated mainland/island camera entities. No files installed into the game.'
