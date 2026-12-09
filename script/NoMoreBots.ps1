<#
  No More Bots - Dead by Daylight region selector (script version)
  ---------------------------------------------------------------
  This is the whole app, as plain text you can read before you run it.

  What it does:
    1. Pings each AWS GameLift region Dead by Daylight uses.
    2. You pick the regions you want and press "Apply & close".
    3. It writes ONE marked block to the Windows hosts file that blocks every
       region you did NOT pick, flushes the DNS cache, and exits.
    4. "Revert" removes that block again (back to the game default).

  What it does NOT do:
    - It does not download or upload anything.
    - It does not stay running: no tray icon, no background process.
    - It does not touch any file except the hosts file (and a one-time backup
      copy saved next to it as hosts.nomorebots.bak).

  If you enjoy the app, please donate on Ko-fi.
  MIT License.
#>

# ---- Change this to your own Ko-fi page ----------------------------------
$KofiUrl = 'https://ko-fi.com/'
# --------------------------------------------------------------------------

$ErrorActionPreference = 'Stop'

# --- Ask for admin rights (needed to edit the hosts file) -----------------
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Start-Process -FilePath 'powershell.exe' -Verb RunAs -ArgumentList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden', '-File', "`"$PSCommandPath`"")
    exit
}

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

# Hide the PowerShell console window behind the app
Add-Type -Namespace RH -Name Win -MemberDefinition @'
[DllImport("kernel32.dll")] public static extern System.IntPtr GetConsoleWindow();
[DllImport("user32.dll")] public static extern bool ShowWindow(System.IntPtr h, int n);
[DllImport("dnsapi.dll")] public static extern bool DnsFlushResolverCache();
'@
$null = [RH.Win]::ShowWindow([RH.Win]::GetConsoleWindow(), 0)

# --- Regions ---------------------------------------------------------------
$Regions = @(
    @{ Name = 'N. Virginia';   Code = 'us-east-1' },      @{ Name = 'Ohio';      Code = 'us-east-2' },
    @{ Name = 'N. California'; Code = 'us-west-1' },      @{ Name = 'Oregon';    Code = 'us-west-2' },
    @{ Name = 'Canada';        Code = 'ca-central-1' },   @{ Name = 'S' + [char]0x00E3 + 'o Paulo'; Code = 'sa-east-1' },
    @{ Name = 'Frankfurt';     Code = 'eu-central-1' },   @{ Name = 'Ireland';   Code = 'eu-west-1' },
    @{ Name = 'London';        Code = 'eu-west-2' },      @{ Name = 'Mumbai';    Code = 'ap-south-1' },
    @{ Name = 'Tokyo';         Code = 'ap-northeast-1' }, @{ Name = 'Seoul';     Code = 'ap-northeast-2' },
    @{ Name = 'Singapore';     Code = 'ap-southeast-1' }, @{ Name = 'Sydney';    Code = 'ap-southeast-2' },
    @{ Name = 'Hong Kong';     Code = 'ap-east-1' }
)

# --- Hosts file ------------------------------------------------------------
$HostsPath  = Join-Path $env:SystemRoot 'System32\drivers\etc\hosts'
$MarkBegin  = '# >>> No More Bots BEGIN (managed by No More Bots, use Revert to remove)'
$MarkEnd    = '# <<< No More Bots END'

function Get-HostsLines {
    if (Test-Path $HostsPath) { return [System.IO.File]::ReadAllLines($HostsPath) } else { return @() }
}

function Get-CleanHostsLines {
    $out = New-Object System.Collections.Generic.List[string]
    $inside = $false
    foreach ($l in Get-HostsLines) {
        if (-not $inside -and ($l.StartsWith('# >>> No More Bots BEGIN') -or $l.StartsWith('# >>> Region' + 'Hop BEGIN'))) { $inside = $true; continue }
        if ($inside -and ($l.StartsWith($MarkEnd) -or $l.StartsWith('# <<< Region' + 'Hop END'))) { $inside = $false; continue }
        if (-not $inside) { $out.Add($l) }
    }
    while ($out.Count -gt 0 -and $out[$out.Count - 1].Trim() -eq '') { $out.RemoveAt($out.Count - 1) }
    return ,$out
}

function Get-BlockedCodes {
    $text = (Get-HostsLines) -join "`n"
    $i = $text.IndexOf('# >>> No More Bots BEGIN')
    if ($i -lt 0) { $i = $text.IndexOf('# >>> Region' + 'Hop BEGIN') }
    if ($i -lt 0) { return $null }
    $section = $text.Substring($i)
    $blocked = @()
    foreach ($r in $Regions) { if ($section.Contains("gamelift.$($r.Code).")) { $blocked += $r.Code } }
    return ,$blocked
}

function Write-Hosts([string[]]$blockCodes) {
    $bak = "$HostsPath.nomorebots.bak"
    if (-not (Test-Path $bak) -and (Test-Path $HostsPath)) { Copy-Item $HostsPath $bak }
    $lines = Get-CleanHostsLines
    if ($blockCodes) {
        $lines.Add('')
        $lines.Add($MarkBegin)
        foreach ($c in $blockCodes) {
            $lines.Add("0.0.0.0 gamelift.$c.amazonaws.com")
            $lines.Add("0.0.0.0 gamelift.$c.api.aws")
            $lines.Add("0.0.0.0 gamelift-ping.$c.api.aws")
        }
        $lines.Add($MarkEnd)
    }
    $item = Get-Item $HostsPath -ErrorAction SilentlyContinue
    if ($item -and $item.IsReadOnly) { $item.IsReadOnly = $false }
    [System.IO.File]::WriteAllText($HostsPath, (($lines -join "`r`n") + "`r`n"), [System.Text.Encoding]::ASCII)
    $null = [RH.Win]::DnsFlushResolverCache()
}

# --- State -----------------------------------------------------------------
$blockedNow = Get-BlockedCodes
$locked = $null -ne $blockedNow
$selected = @{}
foreach ($r in $Regions) { $selected[$r.Code] = $locked -and ($blockedNow -notcontains $r.Code) }

# --- Look ------------------------------------------------------------------
function C([string]$hex) { [System.Drawing.ColorTranslator]::FromHtml($hex) }
$cBg = C '#0E0F12'; $cBar = C '#15171B'; $cPanel = C '#17191E'; $cPanelH = C '#1E2127'
$cBorder = C '#262A31'; $cText = C '#E8E9EC'; $cMuted = C '#9BA1AB'; $cCode = C '#8C93A0'
$cAccent = C '#2DD4BF'; $cAccentH = C '#5EE3D1'; $cSel = C '#0F2B29'; $cOnAccent = C '#04201C'
$cGood = C '#5BD47F'; $cOk = C '#E5B53B'; $cBad = C '#F07A6A'; $cKofi = C '#29ABE0'
$fTitle = New-Object System.Drawing.Font('Segoe UI', 12, [System.Drawing.FontStyle]::Bold)
$fBody  = New-Object System.Drawing.Font('Segoe UI', 9.75)
$fBodyB = New-Object System.Drawing.Font('Segoe UI Semibold', 9.75)
$fSmall = New-Object System.Drawing.Font('Segoe UI', 8.25)
$fLabel = New-Object System.Drawing.Font('Segoe UI Semibold', 9)
$fBtn   = New-Object System.Drawing.Font('Segoe UI', 10.5, [System.Drawing.FontStyle]::Bold)
$fBig   = New-Object System.Drawing.Font('Segoe UI', 19.5, [System.Drawing.FontStyle]::Bold)

function New-Label($text, $x, $y, $w, $h, $font, $color, $align = 'MiddleLeft') {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text; $l.Font = $font; $l.ForeColor = $color; $l.BackColor = [System.Drawing.Color]::Transparent
    $l.SetBounds($x, $y, $w, $h); $l.TextAlign = $align; $l.UseMnemonic = $false
    return $l
}

function New-FlatButton($text, $x, $y, $w, $h, $back, $hover, $fore, $font) {
    $b = New-Object System.Windows.Forms.Button
    $b.Text = $text; $b.Font = $font; $b.ForeColor = $fore; $b.BackColor = $back
    $b.FlatStyle = 'Flat'; $b.FlatAppearance.BorderSize = 1; $b.FlatAppearance.BorderColor = $back
    $b.FlatAppearance.MouseOverBackColor = $hover; $b.FlatAppearance.MouseDownBackColor = $hover
    $b.SetBounds($x, $y, $w, $h); $b.Cursor = 'Hand'; $b.UseMnemonic = $false
    return $b
}

# --- Window ----------------------------------------------------------------
$form = New-Object System.Windows.Forms.Form
$form.Text = 'No More Bots'
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.StartPosition = 'CenterScreen'
$form.ClientSize = New-Object System.Drawing.Size(480, 672)
$form.BackColor = $cBg
$form.ForeColor = $cText
$form.Font = $fBody
$form.AutoScaleMode = 'Dpi'
$form.KeyPreview = $true
$form.Add_KeyDown({ if ($_.KeyCode -eq 'Escape') { $form.Close() } })

$picker = New-Object System.Windows.Forms.Panel
$picker.SetBounds(0, 0, 480, 672); $picker.BackColor = $cBg
$form.Controls.Add($picker)

# header
$picker.Controls.Add((New-Label 'No More Bots' 18 10 135 30 $fTitle $cText))
$picker.Controls.Add((New-Label 'for DBD' 156 16 60 20 $fSmall $cMuted))

# status strip
$status = New-Object System.Windows.Forms.Panel
$status.SetBounds(18, 50, 444, 40); $status.BackColor = $cPanel
$picker.Controls.Add($status)
$curText = 'All regions (game default)'
if ($locked) {
    $names = @($Regions | Where-Object { $blockedNow -notcontains $_.Code } | ForEach-Object { $_.Name })
    $curText = if ($names.Count) { $names -join ', ' } else { 'Everything blocked' }
}
$status.Controls.Add((New-Label 'Current:' 10 0 60 40 $fBody $cMuted))
$curLabel = New-Label $curText 68 0 280 40 $fBodyB $cText
$curLabel.AutoEllipsis = $true
$status.Controls.Add($curLabel)
$reping = New-FlatButton 'Re-ping' 356 5 82 30 $cPanel $cPanelH $cMuted $fSmall
$status.Controls.Add($reping)

# label row
$picker.Controls.Add((New-Label 'PICK YOUR SERVERS' 18 98 240 24 $fLabel $cMuted))
$countLabel = New-Label '' 300 98 162 24 $fSmall $cMuted 'MiddleRight'
$picker.Controls.Add($countLabel)

# region grid
$cells = @{}
$i = 0
foreach ($r in $Regions) {
    $col = $i % 2; $row = [math]::Floor($i / 2)
    $cell = New-Object System.Windows.Forms.Panel
    $cell.SetBounds(18 + $col * 226, 126 + $row * 53, 218, 46)
    $cell.Cursor = 'Hand'
    $cell.Tag = $r.Code
    $name = New-Label $r.Name 10 4 140 20 $fBodyB $cText
    $code = New-Label $r.Code 10 23 140 18 $fSmall $cCode
    $ping = New-Label ([string][char]0x2026) 140 0 68 46 $fBodyB $cMuted 'MiddleRight'
    foreach ($c in @($cell, $name, $code, $ping)) {
        $c.Tag = $r.Code
        $c.Add_Click({
            $k = $this.Tag
            $selected[$k] = -not $selected[$k]
            Update-Cells
        })
    }
    $cell.Controls.AddRange(@($name, $code, $ping))
    # border
    $cell.Add_Paint({
        $k = $this.Tag
        $pen = New-Object System.Drawing.Pen($(if ($selected[$k]) { $cAccent } else { $cBorder }), $(if ($selected[$k]) { 2 } else { 1 }))
        $_.Graphics.DrawRectangle($pen, 0, 0, $this.Width - 1, $this.Height - 1)
        $pen.Dispose()
    })
    $picker.Controls.Add($cell)
    $cells[$r.Code] = @{ Panel = $cell; Ping = $ping }
    $i++
}

function Update-Cells {
    $n = 0
    foreach ($r in $Regions) {
        $p = $cells[$r.Code].Panel
        $p.BackColor = if ($selected[$r.Code]) { $cSel } else { $cPanel }
        $p.Invalidate()
        if ($selected[$r.Code]) { $n++ }
    }
    $countLabel.Text = "$n selected"
}
Update-Cells

# buttons
$revert = New-FlatButton 'Revert' 18 572 120 46 $cPanel $cPanelH $cText $fBodyB
$revert.FlatAppearance.BorderColor = $cBorder
$apply = New-FlatButton 'Apply && close' 146 572 316 46 $cAccent $cAccentH $cOnAccent $fBtn
$apply.UseMnemonic = $true
$picker.Controls.AddRange(@($revert, $apply))

# donate footer
$line = New-Object System.Windows.Forms.Panel
$line.SetBounds(18, 630, 444, 1); $line.BackColor = $cBorder
$picker.Controls.Add($line)
$picker.Controls.Add((New-Label 'If you enjoy the app, please donate on Ko-fi' 18 636 290 32 $fSmall $cMuted))
$kofi = New-FlatButton ([string][char]0x2665 + '  Support on Ko-fi') 318 638 144 28 $cKofi (C '#4BBDEA') (C '#06131A') $fLabel
$kofi.Add_Click({ Start-Process $KofiUrl })
$picker.Controls.Add($kofi)

# --- Done screen -----------------------------------------------------------
$done = New-Object System.Windows.Forms.Panel
$done.SetBounds(0, 0, 480, 672); $done.BackColor = $cBg; $done.Visible = $false
$form.Controls.Add($done)
$check = New-Label ([string][char]0x2713) 200 150 80 80 (New-Object System.Drawing.Font('Segoe UI', 36, [System.Drawing.FontStyle]::Bold)) $cGood 'MiddleCenter'
$doneTitle = New-Label '' 20 240 440 44 $fBig $cText 'MiddleCenter'
$doneText  = New-Label '' 50 290 380 60 $fBody (C '#C9CDD4') 'TopCenter'
$doneNote  = New-Label '' 56 360 368 70 $fBody $cMuted 'MiddleCenter'
$doneNote.BackColor = $cPanel
$doneKofi  = New-Label 'If you enjoy the app, please donate on Ko-fi' 20 460 440 24 $fSmall $cMuted 'MiddleCenter'
$done.Controls.AddRange(@($check, $doneTitle, $doneText, $doneNote, $doneKofi))

$script:countdown = 3
$closeTimer = New-Object System.Windows.Forms.Timer
$closeTimer.Interval = 1000
$closeTimer.Add_Tick({
    $script:countdown--
    if ($script:countdown -le 0) { $closeTimer.Stop(); $form.Close() }
    else { Set-DoneNote }
})
function Set-DoneNote {
    $doneNote.Text = "Closing in $($script:countdown)s. Nothing stays running, so the game gets all of your RAM. Open No More Bots again to change or revert."
}
function Show-Done($title, $text) {
    $doneTitle.Text = $title; $doneText.Text = $text
    Set-DoneNote
    $picker.Visible = $false; $done.Visible = $true
    $closeTimer.Start()
}

$apply.Add_Click({
    $keep = @($Regions | Where-Object { $selected[$_.Code] })
    if ($keep.Count -eq 0) {
        [System.Windows.Forms.MessageBox]::Show('Pick at least one region first, or press Revert to allow all regions.', 'No More Bots') | Out-Null
        return
    }
    try {
        Write-Hosts @($Regions | Where-Object { -not $selected[$_.Code] } | ForEach-Object { $_.Code })
        Show-Done 'Region locked' ("You will only match on: " + (($keep | ForEach-Object { $_.Name }) -join ', ') + ".`nRestart Dead by Daylight if it is already open.")
    } catch {
        [System.Windows.Forms.MessageBox]::Show("Could not write the hosts file.`n`n$($_.Exception.Message)`n`nIf your antivirus protects the hosts file, allow it for this change.", 'No More Bots') | Out-Null
    }
})
$revert.Add_Click({
    try {
        Write-Hosts @()
        Show-Done 'Back to default' "All regions are allowed again.`nRestart Dead by Daylight if it is already open."
    } catch {
        [System.Windows.Forms.MessageBox]::Show("Could not write the hosts file.`n`n$($_.Exception.Message)", 'No More Bots') | Out-Null
    }
})

# --- Ping (TCP connect time to each region, runs without freezing the window)
$script:pings = @()
function Start-Pings {
    $script:pings = @()
    foreach ($r in $Regions) {
        $lbl = $cells[$r.Code].Ping
        $lbl.Text = [string][char]0x2026; $lbl.ForeColor = $cMuted
        $hostName = "gamelift.$($r.Code).amazonaws.com"
        $entry = @{ Code = $r.Code; Sw = [System.Diagnostics.Stopwatch]::StartNew(); Task = $null; Client = $null; Done = $false }
        try {
            $ips = [System.Net.Dns]::GetHostAddresses($hostName) | Where-Object { $_.AddressFamily -eq 'InterNetwork' }
            $ip = $ips | Select-Object -First 1
            if (-not $ip -or $ip.ToString() -eq '0.0.0.0' -or $ip.ToString() -eq '127.0.0.1') {
                $lbl.Text = 'blocked'; $entry.Done = $true
            } else {
                $entry.Client = New-Object System.Net.Sockets.TcpClient
                $entry.Sw.Restart()
                $entry.Task = $entry.Client.ConnectAsync($ip, 443)
            }
        } catch { $lbl.Text = 'n/a'; $entry.Done = $true }
        $script:pings += $entry
    }
    $pingTimer.Start()
}
$pingTimer = New-Object System.Windows.Forms.Timer
$pingTimer.Interval = 50
$pingTimer.Add_Tick({
    $pending = 0
    foreach ($e in $script:pings) {
        if ($e.Done) { continue }
        $lbl = $cells[$e.Code].Ping
        if ($e.Task.IsCompleted) {
            $ms = [int]$e.Sw.ElapsedMilliseconds
            $e.Done = $true
            if ($e.Task.Status -eq 'RanToCompletion') {
                $lbl.Text = "$ms ms"
                $lbl.ForeColor = if ($ms -lt 60) { $cGood } elseif ($ms -lt 150) { $cOk } else { $cBad }
            } else { $lbl.Text = 'n/a' }
            $e.Client.Dispose()
        } elseif ($e.Sw.ElapsedMilliseconds -gt 2500) {
            $e.Done = $true; $lbl.Text = 'n/a'; $e.Client.Dispose()
        } else { $pending++ }
    }
    if ($pending -eq 0) { $pingTimer.Stop() }
})
$reping.Add_Click({ Start-Pings })
$form.Add_Shown({ $form.Activate(); Start-Pings })

[void]$form.ShowDialog()
$form.Dispose()
# The script ends here, so PowerShell exits and nothing keeps running.
