# Archero 2 Bot - control panel (WPF, runs on the PowerShell built into Windows).
# Start it with "A2Bot UI.bat" in the project folder.

Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms

$Root      = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$IniPath   = Join-Path $Root 'config\bot.ini'
$TasksPath = Join-Path $Root 'config\tasks.txt'
$ExePath   = Join-Path $Root 'build\Release\a2bot.exe'
$LogPath   = Join-Path $Root 'a2bot.log'
$TplDir    = Join-Path $Root 'templates\archero2'

# Any unexpected error: show it and keep a copy in ui_error.txt (the window has no console).
trap {
    $msg = $_.Exception.Message + "`r`n" + $_.InvocationInfo.PositionMessage
    try { [System.IO.File]::AppendAllText((Join-Path $Root 'ui_error.txt'), (Get-Date).ToString() + "`r`n" + $msg + "`r`n`r`n") } catch { }
    [System.Windows.MessageBox]::Show($msg, 'Archero 2 Bot - error', 'OK', 'Error') | Out-Null
    continue
}

# ---------------------------------------------------------------- data class
Add-Type -TypeDefinition @"
using System.ComponentModel;
public class UiItem : INotifyPropertyChanged {
    public event PropertyChangedEventHandler PropertyChanged;
    void Raise(string n) { if (PropertyChanged != null) PropertyChanged(this, new PropertyChangedEventArgs(n)); }
    string _name, _title, _desc; bool _enabled;
    public string Name    { get { return _name; }    set { _name = value; Raise("Name"); } }
    public string Title   { get { return _title; }   set { _title = value; Raise("Title"); } }
    public string Desc    { get { return _desc; }    set { _desc = value; Raise("Desc"); } }
    public bool   Enabled { get { return _enabled; } set { _enabled = value; Raise("Enabled"); } }
}
public class LogLine {
    public string Time { get; set; }
    public string Text { get; set; }
    public string Color { get; set; }
}
"@

# ---------------------------------------------------------------- bot.ini helpers
function Get-IniLines { if (Test-Path $IniPath) { return [System.IO.File]::ReadAllLines($IniPath) } else { return @() } }

function Get-Setting([string]$key, [string]$default = '') {
    foreach ($line in Get-IniLines) {
        $code = ($line -split '#', 2)[0]
        if ($code -match ('^\s*' + [regex]::Escape($key) + '\s*=(.*)$')) { return $Matches[1].Trim() }
    }
    return $default
}

function Get-ListSetting([string]$key) {
    return @((Get-Setting $key) -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
}

function Set-Settings([hashtable]$values) {
    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($l in Get-IniLines) { $lines.Add($l) }
    foreach ($key in $values.Keys) {
        $value = [string]$values[$key]
        $done = $false
        for ($i = 0; $i -lt $lines.Count; $i++) {
            $parts = $lines[$i] -split '#', 2
            if ($parts[0] -match ('^\s*' + [regex]::Escape($key) + '\s*=')) {
                $comment = ''
                if ($parts.Count -gt 1) { $comment = '   #' + $parts[1] }
                $lines[$i] = "$key = $value$comment"
                $done = $true
                break
            }
        }
        if (-not $done) { $lines.Add("$key = $value") }
    }
    [System.IO.File]::WriteAllLines($IniPath, $lines)
}

function Get-TaskNames {
    $names = @()
    if (Test-Path $TasksPath) {
        foreach ($line in [System.IO.File]::ReadAllLines($TasksPath)) {
            if ($line -match '^\s*task\s+(\S+)') {
                if ($Matches[1] -notlike 'chapter_*') { $names += $Matches[1] }
            }
        }
    }
    return $names
}

function Get-Pretty([string]$name) {
    $n = $name -replace '^(skill_|guild_store_)', ''
    return (($n -split '_') | ForEach-Object { if ($_.Length) { $_.Substring(0, 1).ToUpper() + $_.Substring(1) } }) -join ' '
}

$TaskInfo = @{
    'collect_energy'    = 'Free energy from the energy icon'
    'quick_hunt'        = 'Claim idle hunt rewards'
    'quick_hunt_energy' = 'Spend leftover energy on Quick Hunts (x1) after chapter runs'
    'guild_help'        = 'Tap the guild help bubble'
    'friends_energy'    = 'Claim & gift energy with friends'
    'camp'              = 'Collect hatched eggs and camp chests'
    'hatchery'          = 'Bulk hatching (see Shop & Camp)'
    'mystling_starup'   = 'Mystling Max Star-Up (free, all aspects)'
    'gear_upgrade'      = 'Upgrade one piece of gear (daily quest)'
    'runes_fuse'        = 'Rune Workshop Quick Fuse - Mondays (free)'
    'ruins_pack'        = 'Rune Ruins Pack: free daily / weekly / monthly'
    'shop_chests'       = 'Free Silver / Obsidian chest draws in the Shop'
    'shop_free_packs'   = 'Shop: free Limited Offer packs + free gold (Top Up)'
    'claim_mail'        = 'Mail: Claim All (arena / guild rewards)'
    'privilege_cards'   = 'Privilege Card: Claim All daily gems'
    'great_value'       = 'Great Value: free Bonus Pack, Battle Pass / Fund claims'
    'umbral_supplies'   = 'Umbral Tempest - Frontline Supplies, Claim All'
    'guild_shop'        = 'Buy shards by priority, skips maxed heroes'
    'seal'              = 'Seal Battle quick raid'
    'shackled_jungle'   = 'Quick raid - Mon / Wed / Fri'
    'abyssal_tide'      = 'Quick raid - Tue / Thu / Sat / Sun'
    'gold_cave'         = 'Gold Cave quick raid'
    'arena'             = '8 fights vs the weakest opponent'
    'peak_arena'        = '2 fights vs the weakest opponent'
}

# ---------------------------------------------------------------- window
$xaml = @'
<Window xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
        xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
        Title="Archero 2 Bot" Width="1120" Height="760" MinWidth="940" MinHeight="620"
        WindowStartupLocation="CenterScreen" Background="#0E1120" FontFamily="Segoe UI" Foreground="#E8EAF6">
  <Window.Resources>
    <SolidColorBrush x:Key="Card" Color="#171B31"/>
    <SolidColorBrush x:Key="CardEdge" Color="#252B4A"/>
    <SolidColorBrush x:Key="Muted" Color="#8C93B8"/>
    <LinearGradientBrush x:Key="Accent" StartPoint="0,0" EndPoint="1,1">
      <GradientStop Color="#FFC53D" Offset="0"/>
      <GradientStop Color="#FF7A1A" Offset="1"/>
    </LinearGradientBrush>

    <Style x:Key="CardBorder" TargetType="Border">
      <Setter Property="Background" Value="{StaticResource Card}"/>
      <Setter Property="BorderBrush" Value="{StaticResource CardEdge}"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="CornerRadius" Value="16"/>
      <Setter Property="Padding" Value="20"/>
      <Setter Property="Margin" Value="0,0,0,16"/>
    </Style>

    <Style x:Key="H2" TargetType="TextBlock">
      <Setter Property="FontSize" Value="17"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Margin" Value="0,0,0,4"/>
    </Style>
    <Style x:Key="Hint" TargetType="TextBlock">
      <Setter Property="Foreground" Value="{StaticResource Muted}"/>
      <Setter Property="FontSize" Value="13"/>
      <Setter Property="TextWrapping" Value="Wrap"/>
    </Style>

    <Style x:Key="Btn" TargetType="Button">
      <Setter Property="Foreground" Value="#E8EAF6"/>
      <Setter Property="Background" Value="#242A4A"/>
      <Setter Property="FontSize" Value="14"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Padding" Value="16,9"/>
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Button">
            <Border x:Name="b" Background="{TemplateBinding Background}" CornerRadius="10" Padding="{TemplateBinding Padding}">
              <ContentPresenter HorizontalAlignment="Center" VerticalAlignment="Center"/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="b" Property="Opacity" Value="0.85"/></Trigger>
              <Trigger Property="IsPressed" Value="True"><Setter TargetName="b" Property="Opacity" Value="0.7"/></Trigger>
              <Trigger Property="IsEnabled" Value="False"><Setter TargetName="b" Property="Opacity" Value="0.35"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
    <Style x:Key="AccentBtn" TargetType="Button" BasedOn="{StaticResource Btn}">
      <Setter Property="Background" Value="{StaticResource Accent}"/>
      <Setter Property="Foreground" Value="#2A1600"/>
    </Style>
    <Style x:Key="SmallBtn" TargetType="Button" BasedOn="{StaticResource Btn}">
      <Setter Property="Padding" Value="12,5"/>
      <Setter Property="FontSize" Value="13"/>
    </Style>

    <Style x:Key="Switch" TargetType="CheckBox">
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Foreground" Value="#E8EAF6"/>
      <Setter Property="FontSize" Value="14"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="CheckBox">
            <StackPanel Orientation="Horizontal">
              <Border x:Name="track" Width="42" Height="24" CornerRadius="12" Background="#2C3358">
                <Ellipse x:Name="knob" Width="18" Height="18" Fill="#C9CDE6" HorizontalAlignment="Left" Margin="3,0,0,0"/>
              </Border>
              <ContentPresenter Margin="10,0,0,0" VerticalAlignment="Center"/>
            </StackPanel>
            <ControlTemplate.Triggers>
              <Trigger Property="IsChecked" Value="True">
                <Setter TargetName="track" Property="Background" Value="{StaticResource Accent}"/>
                <Setter TargetName="knob" Property="HorizontalAlignment" Value="Right"/>
                <Setter TargetName="knob" Property="Margin" Value="0,0,3,0"/>
                <Setter TargetName="knob" Property="Fill" Value="White"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <Style x:Key="Pill" TargetType="RadioButton">
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Foreground" Value="#C9CDE6"/>
      <Setter Property="FontSize" Value="13"/>
      <Setter Property="FontWeight" Value="SemiBold"/>
      <Setter Property="Margin" Value="0,0,8,0"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="RadioButton">
            <Border x:Name="p" CornerRadius="16" Padding="14,7" Background="#232948">
              <ContentPresenter/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsChecked" Value="True">
                <Setter TargetName="p" Property="Background" Value="{StaticResource Accent}"/>
                <Setter Property="Foreground" Value="#2A1600"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <Style x:Key="Nav" TargetType="RadioButton">
      <Setter Property="Cursor" Value="Hand"/>
      <Setter Property="Foreground" Value="#9CA3C9"/>
      <Setter Property="FontSize" Value="15"/>
      <Setter Property="Margin" Value="0,0,0,6"/>
      <Setter Property="GroupName" Value="nav"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="RadioButton">
            <Border x:Name="n" CornerRadius="12" Padding="16,11" Background="Transparent">
              <ContentPresenter/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsMouseOver" Value="True"><Setter TargetName="n" Property="Background" Value="#1B2040"/></Trigger>
              <Trigger Property="IsChecked" Value="True">
                <Setter TargetName="n" Property="Background" Value="#232A52"/>
                <Setter Property="Foreground" Value="#FFC53D"/>
                <Setter Property="FontWeight" Value="SemiBold"/>
              </Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <Style x:Key="Field" TargetType="TextBox">
      <Setter Property="Background" Value="#10142A"/>
      <Setter Property="Foreground" Value="#E8EAF6"/>
      <Setter Property="BorderBrush" Value="#2C3358"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="Padding" Value="8,6"/>
      <Setter Property="FontSize" Value="14"/>
      <Setter Property="CaretBrush" Value="#FFC53D"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="TextBox">
            <Border Background="{TemplateBinding Background}" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="1" CornerRadius="8">
              <ScrollViewer x:Name="PART_ContentHost" Margin="{TemplateBinding Padding}"/>
            </Border>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <Style TargetType="ListBoxItem">
      <Setter Property="Padding" Value="0"/>
      <Setter Property="Margin" Value="0,0,0,6"/>
      <Setter Property="HorizontalContentAlignment" Value="Stretch"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="ListBoxItem">
            <Border x:Name="r" CornerRadius="10" Background="#1E2340" BorderBrush="Transparent" BorderThickness="1" Padding="12,8">
              <ContentPresenter/>
            </Border>
            <ControlTemplate.Triggers>
              <Trigger Property="IsSelected" Value="True"><Setter TargetName="r" Property="BorderBrush" Value="#FFC53D"/></Trigger>
            </ControlTemplate.Triggers>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>

    <DataTemplate x:Key="PriorityItem">
      <Grid>
        <Grid.ColumnDefinitions>
          <ColumnDefinition Width="Auto"/>
          <ColumnDefinition Width="*"/>
        </Grid.ColumnDefinitions>
        <CheckBox Style="{StaticResource Switch}" IsChecked="{Binding Enabled, Mode=TwoWay}" VerticalAlignment="Center"/>
        <TextBlock Grid.Column="1" Text="{Binding Title}" FontSize="14" Margin="12,0,0,0" VerticalAlignment="Center"/>
      </Grid>
    </DataTemplate>
  </Window.Resources>

  <Grid>
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="230"/>
      <ColumnDefinition Width="*"/>
    </Grid.ColumnDefinitions>

    <!-- sidebar -->
    <Border Background="#0A0D1A" BorderBrush="#1C2140" BorderThickness="0,0,1,0">
      <DockPanel Margin="18,22,18,18">
        <StackPanel DockPanel.Dock="Top" Orientation="Horizontal" Margin="4,0,0,26">
          <Border Width="44" Height="44" CornerRadius="12" Background="{StaticResource Accent}">
            <Viewbox Margin="9">
              <Canvas Width="24" Height="24">
                <Path Stroke="#2A1600" StrokeThickness="2.2" StrokeStartLineCap="Round" StrokeEndLineCap="Round"
                      Data="M6,3 Q18,12 6,21 M6,3 L6,21 M3,12 L21,12 M17,8 L21,12 L17,16"/>
              </Canvas>
            </Viewbox>
          </Border>
          <StackPanel Margin="12,0,0,0" VerticalAlignment="Center">
            <TextBlock Text="Archero 2" FontSize="18" FontWeight="Bold"/>
            <TextBlock Text="Bot control" FontSize="12" Foreground="{StaticResource Muted}"/>
          </StackPanel>
        </StackPanel>

        <StackPanel DockPanel.Dock="Bottom">
          <Border CornerRadius="12" Background="#141936" Padding="14,12">
            <StackPanel>
              <StackPanel Orientation="Horizontal">
                <Ellipse x:Name="PhoneDot" Width="10" Height="10" Fill="#5B6185" VerticalAlignment="Center"/>
                <TextBlock x:Name="PhoneText" Text="Phone: checking..." Margin="8,0,0,0" FontSize="13"/>
              </StackPanel>
              <Button x:Name="BtnCheckPhone" Style="{StaticResource SmallBtn}" Content="Check again" Margin="0,10,0,0" HorizontalAlignment="Left"/>
            </StackPanel>
          </Border>
        </StackPanel>

        <StackPanel>
          <RadioButton x:Name="NavDash"     Style="{StaticResource Nav}" Content="Dashboard" IsChecked="True"/>
          <RadioButton x:Name="NavTasks"    Style="{StaticResource Nav}" Content="Daily tasks"/>
          <RadioButton x:Name="NavBattle"   Style="{StaticResource Nav}" Content="Chapter runs"/>
          <RadioButton x:Name="NavShop"     Style="{StaticResource Nav}" Content="Shop &amp; Camp"/>
          <RadioButton x:Name="NavSettings" Style="{StaticResource Nav}" Content="Settings"/>
        </StackPanel>
      </DockPanel>
    </Border>

    <Grid Grid.Column="1" Margin="28,22,28,20">
      <Grid.RowDefinitions>
        <RowDefinition Height="Auto"/>
        <RowDefinition Height="*"/>
      </Grid.RowDefinitions>

      <!-- header -->
      <Grid Margin="0,0,0,18">
        <StackPanel>
          <TextBlock x:Name="PageTitle" Text="Dashboard" FontSize="28" FontWeight="Bold"/>
          <TextBlock x:Name="PageHint" Text="Start the bot and watch what it does" Style="{StaticResource Hint}" Margin="0,2,0,0"/>
        </StackPanel>
        <StackPanel Orientation="Horizontal" HorizontalAlignment="Right" VerticalAlignment="Center">
          <TextBlock x:Name="SavedNote" Text="" Foreground="#7BE495" FontSize="13" VerticalAlignment="Center" Margin="0,0,12,0"/>
          <Button x:Name="BtnSave" Style="{StaticResource AccentBtn}" Content="Save settings" Visibility="Collapsed"/>
        </StackPanel>
      </Grid>

      <!-- ============ DASHBOARD ============ -->
      <Grid x:Name="PageDash" Grid.Row="1">
        <Grid.RowDefinitions>
          <RowDefinition Height="Auto"/>
          <RowDefinition Height="*"/>
        </Grid.RowDefinitions>
        <Grid Margin="0,0,0,0">
          <Grid.ColumnDefinitions>
            <ColumnDefinition Width="1.3*"/>
            <ColumnDefinition Width="16"/>
            <ColumnDefinition Width="*"/>
          </Grid.ColumnDefinitions>
          <Border Style="{StaticResource CardBorder}">
            <Grid>
              <StackPanel>
                <TextBlock Text="BOT STATUS" FontSize="12" Foreground="{StaticResource Muted}" FontWeight="SemiBold"/>
                <StackPanel Orientation="Horizontal" Margin="0,8,0,0">
                  <Ellipse x:Name="StatusDot" Width="14" Height="14" Fill="#5B6185" VerticalAlignment="Center"/>
                  <TextBlock x:Name="StatusText" Text="Stopped" FontSize="26" FontWeight="Bold" Margin="10,0,0,0"/>
                </StackPanel>
                <TextBlock x:Name="StatusSub" Text="Press Start to run the daily loop" Style="{StaticResource Hint}" Margin="0,6,0,0"/>
              </StackPanel>
              <StackPanel Orientation="Horizontal" HorizontalAlignment="Right" VerticalAlignment="Bottom">
                <Button x:Name="BtnStop" Style="{StaticResource Btn}" Content="Stop" Margin="0,0,10,0" IsEnabled="False"/>
                <Button x:Name="BtnStart" Style="{StaticResource AccentBtn}" Content="Start loop" Padding="26,12" FontSize="16"/>
              </StackPanel>
            </Grid>
          </Border>
          <Border Grid.Column="2" Style="{StaticResource CardBorder}">
            <StackPanel>
              <TextBlock Text="QUICK ACTIONS" FontSize="12" Foreground="{StaticResource Muted}" FontWeight="SemiBold" Margin="0,0,0,12"/>
              <WrapPanel>
                <Button x:Name="BtnChapter" Style="{StaticResource SmallBtn}" Content="One chapter run" Margin="0,0,8,8"/>
                <Button x:Name="BtnChapterAll" Style="{StaticResource SmallBtn}" Content="All chapter runs" Margin="0,0,8,8" ToolTip="Reads your energy, then plays chapter 42 as many times as it allows"/>
                <Button x:Name="BtnShot" Style="{StaticResource SmallBtn}" Content="Screenshot" Margin="0,0,8,8"/>
                <Button x:Name="BtnSelfTest" Style="{StaticResource SmallBtn}" Content="Self-test" Margin="0,0,8,8" ToolTip="Visits every screen and checks that the bot still recognises it (after a game update). Report: screenshots\selftest\report.txt"/>
                <Button x:Name="BtnSelfFix" Style="{StaticResource SmallBtn}" Content="Self-test + fix" Margin="0,0,8,8" ToolTip="Same, and recrops the pictures a game update changed (old ones kept in templates\archero2\_old)"/>
                <Button x:Name="BtnReport" Style="{StaticResource SmallBtn}" Content="Self-test report" Margin="0,0,8,8"/>
                <Button x:Name="BtnFolder" Style="{StaticResource SmallBtn}" Content="Open folder" Margin="0,0,8,8"/>
                <Button x:Name="BtnBuild" Style="{StaticResource SmallBtn}" Content="Rebuild bot" Margin="0,0,8,8"/>
              </WrapPanel>
            </StackPanel>
          </Border>
        </Grid>
        <Border Grid.Row="1" Style="{StaticResource CardBorder}" Margin="0" Padding="0">
          <DockPanel>
            <Grid DockPanel.Dock="Top" Margin="20,16,20,8">
              <TextBlock Text="Live log" Style="{StaticResource H2}"/>
              <Button x:Name="BtnClearLog" Style="{StaticResource SmallBtn}" Content="Clear view" HorizontalAlignment="Right"/>
            </Grid>
            <ListBox x:Name="LogList" Background="Transparent" BorderThickness="0" Margin="12,0,12,12"
                     ScrollViewer.HorizontalScrollBarVisibility="Disabled" VirtualizingStackPanel.IsVirtualizing="True">
              <ListBox.ItemContainerStyle>
                <Style TargetType="ListBoxItem">
                  <Setter Property="Template">
                    <Setter.Value>
                      <ControlTemplate TargetType="ListBoxItem"><ContentPresenter Margin="8,2"/></ControlTemplate>
                    </Setter.Value>
                  </Setter>
                </Style>
              </ListBox.ItemContainerStyle>
              <ListBox.ItemTemplate>
                <DataTemplate>
                  <Grid>
                    <Grid.ColumnDefinitions>
                      <ColumnDefinition Width="72"/>
                      <ColumnDefinition Width="*"/>
                    </Grid.ColumnDefinitions>
                    <TextBlock Text="{Binding Time}" Foreground="#5B6185" FontFamily="Consolas" FontSize="13"/>
                    <TextBlock Grid.Column="1" Text="{Binding Text}" Foreground="{Binding Color}" FontFamily="Consolas" FontSize="13" TextWrapping="Wrap"/>
                  </Grid>
                </DataTemplate>
              </ListBox.ItemTemplate>
            </ListBox>
          </DockPanel>
        </Border>
      </Grid>

      <!-- ============ TASKS ============ -->
      <Border x:Name="PageTasks" Grid.Row="1" Style="{StaticResource CardBorder}" Margin="0" Visibility="Collapsed">
        <DockPanel>
          <TextBlock DockPanel.Dock="Top" Style="{StaticResource Hint}" Margin="0,0,0,14"
                     Text="Switched on = part of the automatic loop, in this order. Run now calls a task once (also ignores the once-a-day limit)."/>
          <ListBox x:Name="TaskList" Background="Transparent" BorderThickness="0" ScrollViewer.HorizontalScrollBarVisibility="Disabled">
            <ListBox.ItemTemplate>
              <DataTemplate>
                <Grid>
                  <Grid.ColumnDefinitions>
                    <ColumnDefinition Width="Auto"/>
                    <ColumnDefinition Width="*"/>
                    <ColumnDefinition Width="Auto"/>
                  </Grid.ColumnDefinitions>
                  <CheckBox Style="{StaticResource Switch}" IsChecked="{Binding Enabled, Mode=TwoWay}" VerticalAlignment="Center"/>
                  <StackPanel Grid.Column="1" Margin="14,0,0,0">
                    <TextBlock Text="{Binding Title}" FontSize="15" FontWeight="SemiBold"/>
                    <TextBlock Text="{Binding Desc}" FontSize="12" Foreground="#8C93B8"/>
                  </StackPanel>
                  <Button Grid.Column="2" Style="{StaticResource SmallBtn}" Content="Run now" Tag="{Binding Name}" VerticalAlignment="Center"/>
                </Grid>
              </DataTemplate>
            </ListBox.ItemTemplate>
          </ListBox>
        </DockPanel>
      </Border>

      <!-- ============ CHAPTER RUNS ============ -->
      <ScrollViewer x:Name="PageBattle" Grid.Row="1" VerticalScrollBarVisibility="Auto" Visibility="Collapsed">
        <Grid>
          <Grid.ColumnDefinitions>
            <ColumnDefinition Width="*"/>
            <ColumnDefinition Width="16"/>
            <ColumnDefinition Width="*"/>
          </Grid.ColumnDefinitions>
          <StackPanel>
            <Border Style="{StaticResource CardBorder}">
              <StackPanel>
                <TextBlock Text="Schedule" Style="{StaticResource H2}"/>
                <TextBlock Text="Chapter 42 runs happen every Nth cycle; leftover energy then goes to Quick Hunts." Style="{StaticResource Hint}" Margin="0,0,0,14"/>
                <Grid>
                  <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="90"/></Grid.ColumnDefinitions>
                  <Grid.RowDefinitions><RowDefinition/><RowDefinition/><RowDefinition/></Grid.RowDefinitions>
                  <TextBlock Text="Run chapters every N cycles (0 = never)" VerticalAlignment="Center"/>
                  <TextBox x:Name="SetEvery" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
                  <TextBlock Grid.Row="1" Text="Runs per session" VerticalAlignment="Center"/>
                  <TextBox x:Name="SetRuns" Grid.Row="1" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
                  <TextBlock Grid.Row="2" Text="Give up a run after (minutes)" VerticalAlignment="Center"/>
                  <TextBox x:Name="SetMaxMin" Grid.Row="2" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
                </Grid>
                <CheckBox x:Name="SetHuntAfter" Style="{StaticResource Switch}" Content="Quick Hunts with leftover energy" Margin="0,14,0,0"/>
              </StackPanel>
            </Border>
            <Border Style="{StaticResource CardBorder}">
              <StackPanel>
                <TextBlock Text="During the run" Style="{StaticResource H2}"/>
                <CheckBox x:Name="SetRevive" Style="{StaticResource Switch}" Content="Revive when the hero dies" Margin="0,10,0,0"/>
                <TextBlock Text="Devil's offer (costs max HP)" Margin="0,18,0,8"/>
                <StackPanel Orientation="Horizontal">
                  <RadioButton x:Name="DevilReject" Style="{StaticResource Pill}" GroupName="devil" Content="Always reject"/>
                  <RadioButton x:Name="DevilSign" Style="{StaticResource Pill}" GroupName="devil" Content="Always sign"/>
                </StackPanel>
              </StackPanel>
            </Border>
          </StackPanel>
          <Border Grid.Column="2" Style="{StaticResource CardBorder}">
            <DockPanel>
              <StackPanel DockPanel.Dock="Top">
                <TextBlock Text="Skill priority" Style="{StaticResource H2}"/>
                <TextBlock Text="Top = picked first. Switch off skills the bot should only take as a last resort." Style="{StaticResource Hint}" Margin="0,0,0,12"/>
              </StackPanel>
              <StackPanel DockPanel.Dock="Bottom" Orientation="Horizontal" Margin="0,10,0,0">
                <Button x:Name="SkillUp" Style="{StaticResource SmallBtn}" Content="Move up" Margin="0,0,8,0"/>
                <Button x:Name="SkillDown" Style="{StaticResource SmallBtn}" Content="Move down"/>
              </StackPanel>
              <ListBox x:Name="SkillList" Background="Transparent" BorderThickness="0" MinHeight="300" ItemTemplate="{StaticResource PriorityItem}"/>
            </DockPanel>
          </Border>
        </Grid>
      </ScrollViewer>

      <!-- ============ SHOP & CAMP ============ -->
      <ScrollViewer x:Name="PageShop" Grid.Row="1" VerticalScrollBarVisibility="Auto" Visibility="Collapsed">
        <Grid>
          <Grid.ColumnDefinitions>
            <ColumnDefinition Width="*"/>
            <ColumnDefinition Width="16"/>
            <ColumnDefinition Width="*"/>
          </Grid.ColumnDefinitions>
          <Border Style="{StaticResource CardBorder}">
            <DockPanel>
              <StackPanel DockPanel.Dock="Top">
                <TextBlock Text="Guild Store shards" Style="{StaticResource H2}"/>
                <TextBlock Text="Bought top to bottom with Max. Maxed heroes are detected and skipped automatically." Style="{StaticResource Hint}" Margin="0,0,0,12"/>
              </StackPanel>
              <StackPanel DockPanel.Dock="Bottom" Orientation="Horizontal" Margin="0,10,0,0">
                <Button x:Name="ShopUp" Style="{StaticResource SmallBtn}" Content="Move up" Margin="0,0,8,0"/>
                <Button x:Name="ShopDown" Style="{StaticResource SmallBtn}" Content="Move down"/>
              </StackPanel>
              <ListBox x:Name="ShopList" Background="Transparent" BorderThickness="0" MinHeight="280" ItemTemplate="{StaticResource PriorityItem}"/>
            </DockPanel>
          </Border>
          <StackPanel Grid.Column="2">
            <Border Style="{StaticResource CardBorder}">
              <StackPanel>
                <TextBlock Text="Hatchery" Style="{StaticResource H2}"/>
                <TextBlock Text="Bulk Hatching uses these eggs first:" Style="{StaticResource Hint}" Margin="0,0,0,10"/>
                <StackPanel Orientation="Horizontal">
                  <RadioButton x:Name="RarityHigh" Style="{StaticResource Pill}" GroupName="rarity" Content="Highest rarity first"/>
                  <RadioButton x:Name="RarityLow" Style="{StaticResource Pill}" GroupName="rarity" Content="Lowest rarity first"/>
                </StackPanel>
                <CheckBox x:Name="SetHatchPause" Style="{StaticResource Switch}" Content="Pause hatching (saving eggs for Contract Mystling)" Margin="0,18,0,0"/>
              </StackPanel>
            </Border>
          </StackPanel>
        </Grid>
      </ScrollViewer>

      <!-- ============ SETTINGS ============ -->
      <ScrollViewer x:Name="PageSettings" Grid.Row="1" VerticalScrollBarVisibility="Auto" Visibility="Collapsed">
        <StackPanel MaxWidth="720" HorizontalAlignment="Left">
          <Border Style="{StaticResource CardBorder}">
            <StackPanel>
              <TextBlock Text="Phone connection" Style="{StaticResource H2}"/>
              <TextBlock Text="adb.exe location, and the phone's serial from 'adb devices' (empty = the only connected phone)." Style="{StaticResource Hint}" Margin="0,0,0,12"/>
              <TextBlock Text="adb path" Margin="0,0,0,4"/>
              <TextBox x:Name="SetAdb" Style="{StaticResource Field}" Margin="0,0,0,10"/>
              <TextBlock Text="Device serial" Margin="0,0,0,4"/>
              <TextBox x:Name="SetDevice" Style="{StaticResource Field}"/>
            </StackPanel>
          </Border>
          <Border Style="{StaticResource CardBorder}">
            <StackPanel>
              <TextBlock Text="Loop" Style="{StaticResource H2}"/>
              <Grid Margin="0,8,0,0">
                <Grid.ColumnDefinitions><ColumnDefinition Width="*"/><ColumnDefinition Width="110"/></Grid.ColumnDefinitions>
                <Grid.RowDefinitions><RowDefinition/><RowDefinition/><RowDefinition/></Grid.RowDefinitions>
                <TextBlock Text="Minutes between cycles" VerticalAlignment="Center"/>
                <TextBox x:Name="SetInterval" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
                <TextBlock Grid.Row="1" Text="Image match strictness (0.80 - 0.95)" VerticalAlignment="Center"/>
                <TextBox x:Name="SetThreshold" Grid.Row="1" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
                <TextBlock Grid.Row="2" Text="Pause after each tap (ms)" VerticalAlignment="Center"/>
                <TextBox x:Name="SetTapDelay" Grid.Row="2" Grid.Column="1" Style="{StaticResource Field}" Margin="0,4"/>
              </Grid>
              <CheckBox x:Name="SetScreenOn" Style="{StaticResource Switch}" Content="Keep the phone screen on while plugged in" Margin="0,14,0,0"/>
            </StackPanel>
          </Border>
        </StackPanel>
      </ScrollViewer>
    </Grid>
  </Grid>
</Window>
'@

$window = [Windows.Markup.XamlReader]::Parse($xaml)
$ui = @{}
foreach ($n in 'PhoneDot','PhoneText','BtnCheckPhone','NavDash','NavTasks','NavBattle','NavShop','NavSettings',
               'PageTitle','PageHint','SavedNote','BtnSave','PageDash','PageTasks','PageBattle','PageShop','PageSettings',
               'StatusDot','StatusText','StatusSub','BtnStop','BtnStart','BtnChapter','BtnChapterAll','BtnShot','BtnSelfTest','BtnSelfFix','BtnReport','BtnFolder','BtnBuild',
               'BtnClearLog','LogList','TaskList','SetEvery','SetRuns','SetMaxMin','SetHuntAfter','SetRevive',
               'DevilReject','DevilSign','SkillList','SkillUp','SkillDown','ShopList','ShopUp','ShopDown',
               'RarityHigh','RarityLow','SetHatchPause','SetAdb','SetDevice','SetInterval','SetThreshold','SetTapDelay','SetScreenOn') {
    $ui[$n] = $window.FindName($n)
}

function Show-Error([string]$msg) {
    [System.Windows.MessageBox]::Show($msg, 'Archero 2 Bot', 'OK', 'Warning') | Out-Null
}

# ---------------------------------------------------------------- collections
$Tasks  = New-Object System.Collections.ObjectModel.ObservableCollection[UiItem]
$Skills = New-Object System.Collections.ObjectModel.ObservableCollection[UiItem]
$Shop   = New-Object System.Collections.ObjectModel.ObservableCollection[UiItem]
$LogItems = New-Object System.Collections.ObjectModel.ObservableCollection[LogLine]
$ui.TaskList.ItemsSource  = $Tasks
$ui.SkillList.ItemsSource = $Skills
$ui.ShopList.ItemsSource  = $Shop
$ui.LogList.ItemsSource   = $LogItems

function New-UiItem([string]$name, [string]$title, [string]$desc, [bool]$enabled) {
    $it = New-Object UiItem
    $it.Name = $name; $it.Title = $title; $it.Desc = $desc; $it.Enabled = $enabled
    return $it
}

# Ordered list: enabled entries in saved order, then the rest.
function Fill-Priority($collection, [string[]]$saved, [string[]]$all) {
    $collection.Clear()
    foreach ($n in $saved) { if ($all -contains $n) { $collection.Add((New-UiItem $n (Get-Pretty $n) '' $true)) } }
    foreach ($n in $all)   { if ($saved -notcontains $n) { $collection.Add((New-UiItem $n (Get-Pretty $n) '' $false)) } }
}

function Get-TemplateNames([string]$prefix, [string[]]$exclude) {
    if (-not (Test-Path $TplDir)) { return @() }
    return @(Get-ChildItem $TplDir -Filter "$prefix*.png" | ForEach-Object { $_.BaseName } | Where-Object { $exclude -notcontains $_ } | Sort-Object)
}

# ---------------------------------------------------------------- load / save settings
function Load-All {
    $daily = Get-ListSetting 'daily_tasks'
    $after = Get-ListSetting 'after_chapter_tasks'
    $Tasks.Clear()
    $names = Get-TaskNames
    foreach ($n in $daily) { if ($names -contains $n) { $Tasks.Add((New-UiItem $n (Get-Pretty $n) $TaskInfo[$n] $true)) } }
    foreach ($n in $names) {
        if (($daily -notcontains $n) -and ($n -ne 'quick_hunt_energy')) {
            $desc = $TaskInfo[$n]; if (-not $desc) { $desc = 'Custom task from tasks.txt' }
            $Tasks.Add((New-UiItem $n (Get-Pretty $n) $desc $false))
        }
    }

    Fill-Priority $Skills (Get-ListSetting 'skill_priority') (Get-TemplateNames 'skill_' @('skill_choose_title'))
    Fill-Priority $Shop (Get-ListSetting 'guild_shop_priority') (Get-TemplateNames 'guild_store_' @())

    $ui.SetEvery.Text     = Get-Setting 'chapter_every_n_cycles' '3'
    $ui.SetRuns.Text      = Get-Setting 'chapter_runs_per_session' '2'
    $ui.SetMaxMin.Text    = Get-Setting 'chapter_max_minutes' '30'
    $ui.SetHuntAfter.IsChecked = ($after -contains 'quick_hunt_energy')
    $ui.SetRevive.IsChecked = ((Get-Setting 'revive' 'false') -eq 'true')
    if ((Get-Setting 'devil_action' 'reject') -eq 'sign') { $ui.DevilSign.IsChecked = $true } else { $ui.DevilReject.IsChecked = $true }
    if ((Get-Setting 'hatch_rarity' 'high') -eq 'low') { $ui.RarityLow.IsChecked = $true } else { $ui.RarityHigh.IsChecked = $true }
    $ui.SetHatchPause.IsChecked = ((Get-Setting 'hatching_paused' 'false') -eq 'true')
    $ui.SetAdb.Text       = Get-Setting 'adb_path' 'adb'
    $ui.SetDevice.Text    = Get-Setting 'device' ''
    $ui.SetInterval.Text  = Get-Setting 'cycle_interval_min' '60'
    $ui.SetThreshold.Text = Get-Setting 'match_threshold' '0.85'
    $ui.SetTapDelay.Text  = Get-Setting 'tap_delay_ms' '900'
    $ui.SetScreenOn.IsChecked = ((Get-Setting 'keep_screen_on' 'true') -eq 'true')
}

function Test-Number([string]$text, [string]$label) {
    $d = 0.0
    if (-not [double]::TryParse($text.Trim(), [System.Globalization.NumberStyles]::Float, [System.Globalization.CultureInfo]::InvariantCulture, [ref]$d)) {
        throw "'$label' must be a number (got '$text')."
    }
    return $text.Trim()
}

function Save-All {
    try {
        $vals = @{}
        $vals['daily_tasks'] = (@($Tasks | Where-Object { $_.Enabled } | ForEach-Object { $_.Name }) -join ', ')
        if ($ui.SetHuntAfter.IsChecked) { $vals['after_chapter_tasks'] = 'quick_hunt_energy' } else { $vals['after_chapter_tasks'] = '' }
        $vals['skill_priority'] = (@($Skills | Where-Object { $_.Enabled } | ForEach-Object { $_.Name }) -join ', ')
        $vals['guild_shop_priority'] = (@($Shop | Where-Object { $_.Enabled } | ForEach-Object { $_.Name }) -join ', ')
        $vals['chapter_every_n_cycles']   = Test-Number $ui.SetEvery.Text 'Run chapters every N cycles'
        $vals['chapter_runs_per_session'] = Test-Number $ui.SetRuns.Text 'Runs per session'
        $vals['chapter_max_minutes']      = Test-Number $ui.SetMaxMin.Text 'Give up a run after'
        if ($ui.SetRevive.IsChecked) { $vals['revive'] = 'true' } else { $vals['revive'] = 'false' }
        if ($ui.DevilSign.IsChecked) { $vals['devil_action'] = 'sign' } else { $vals['devil_action'] = 'reject' }
        if ($ui.RarityLow.IsChecked) { $vals['hatch_rarity'] = 'low' } else { $vals['hatch_rarity'] = 'high' }
        if ($ui.SetHatchPause.IsChecked) { $vals['hatching_paused'] = 'true' } else { $vals['hatching_paused'] = 'false' }
        $vals['adb_path'] = $ui.SetAdb.Text.Trim()
        $vals['device']   = $ui.SetDevice.Text.Trim()
        $vals['cycle_interval_min'] = Test-Number $ui.SetInterval.Text 'Minutes between cycles'
        $vals['match_threshold']    = Test-Number $ui.SetThreshold.Text 'Image match strictness'
        $vals['tap_delay_ms']       = Test-Number $ui.SetTapDelay.Text 'Pause after each tap'
        if ($ui.SetScreenOn.IsChecked) { $vals['keep_screen_on'] = 'true' } else { $vals['keep_screen_on'] = 'false' }
        Set-Settings $vals
        $ui.SavedNote.Text = 'Saved ' + (Get-Date -Format 'HH:mm:ss')
        if (Test-BotRunning) { $ui.SavedNote.Text += ' - restart the loop to use them' }
    } catch {
        Show-Error ("Could not save: " + $_.Exception.Message)
    }
}

# ---------------------------------------------------------------- bot process
$script:BotProc = $null
$script:BotMode = ''

function Test-BotRunning { return ($script:BotProc -ne $null -and -not $script:BotProc.HasExited) }

function Start-BotProcess([string]$arguments, [string]$mode) {
    if (-not (Test-Path $ExePath)) { Show-Error "a2bot.exe not found. Press 'Rebuild bot' first."; return }
    if (Test-BotRunning) { Show-Error "The bot is busy ($script:BotMode). Stop it first."; return }
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $ExePath
    $psi.Arguments = $arguments
    $psi.WorkingDirectory = $Root
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $script:BotProc = [System.Diagnostics.Process]::Start($psi)
    $script:BotMode = $mode
    Update-Status
}

function Stop-Bot {
    if (Test-BotRunning) {
        try { $script:BotProc.Kill() } catch { }
        Add-Log '' 'Stopped by you' '#FFC53D'
    }
    Update-Status
}

function Update-Status {
    $running = Test-BotRunning
    if ($running) {
        $ui.StatusDot.Fill = '#3DDC84'
        $ui.StatusText.Text = 'Running'
        $ui.StatusSub.Text = $script:BotMode
    } else {
        $ui.StatusDot.Fill = '#5B6185'
        $ui.StatusText.Text = 'Stopped'
        $ui.StatusSub.Text = 'Press Start to run the daily loop'
    }
    $ui.BtnStart.IsEnabled = -not $running
    $ui.BtnStop.IsEnabled = $running
    $ui.BtnChapter.IsEnabled = -not $running
    $ui.BtnChapterAll.IsEnabled = -not $running
    $ui.BtnShot.IsEnabled = -not $running
    $ui.BtnSelfTest.IsEnabled = -not $running
    $ui.BtnSelfFix.IsEnabled = -not $running
}

# ---------------------------------------------------------------- phone check
function Update-Phone {
    $adb = $ui.SetAdb.Text.Trim(); if (-not $adb) { $adb = 'adb' }
    $serial = $ui.SetDevice.Text.Trim()
    try {
        $argList = @()
        if ($serial) { $argList += @('-s', $serial) }
        $argList += 'get-state'
        $state = (& $adb @argList 2>$null | Out-String).Trim()
    } catch { $state = '' }
    if ($state -eq 'device') {
        $ui.PhoneDot.Fill = '#3DDC84'; $ui.PhoneText.Text = 'Phone connected'
    } else {
        $ui.PhoneDot.Fill = '#FF5D5D'; $ui.PhoneText.Text = 'Phone not found'
    }
}

# ---------------------------------------------------------------- live log
$script:LogPos = 0
if (Test-Path $LogPath) { $script:LogPos = [Math]::Max(0, (Get-Item $LogPath).Length - 12000) }

function Add-Log([string]$time, [string]$text, [string]$color) {
    $l = New-Object LogLine
    $l.Time = $time; $l.Text = $text; $l.Color = $color
    $LogItems.Add($l)
    while ($LogItems.Count -gt 600) { $LogItems.RemoveAt(0) }
}

function Read-NewLog {
    if (-not (Test-Path $LogPath)) { return }
    $text = ''
    $fs = [System.IO.File]::Open($LogPath, 'Open', 'Read', 'ReadWrite')
    try {
        if ($script:LogPos -gt $fs.Length) { $script:LogPos = 0 }
        [void]$fs.Seek($script:LogPos, 'Begin')
        $sr = New-Object System.IO.StreamReader($fs)
        $text = $sr.ReadToEnd()
        $script:LogPos = $fs.Length
    } finally { $fs.Close() }
    if (-not $text) { return }
    foreach ($line in ($text -split "`r?`n")) {
        if (-not $line.Trim()) { continue }
        if ($line -match '^\[\d{4}-\d\d-\d\d (\d\d:\d\d:\d\d)\] (\w+)\s+(.*)$') {
            $time = $Matches[1]; $level = $Matches[2]; $msg = $Matches[3]
            $color = '#C9CDE6'
            if ($level -eq 'WARN') { $color = '#FFC53D' }
            elseif ($level -eq 'ERROR') { $color = '#FF6B6B' }
            elseif ($msg -match '^(Task start|Task done|Chapter run started|Run finished|=== Cycle|Energy |Chapter runs done)') { $color = '#7BE495' }
            elseif ($msg -match '^\s') { $color = '#9CA3C9' }
            Add-Log $time $msg $color
        } else {
            Add-Log '' $line '#9CA3C9'
        }
    }
    if ($ui.LogList.Items.Count -gt 0) { $ui.LogList.ScrollIntoView($ui.LogList.Items[$ui.LogList.Items.Count - 1]) }
}

# ---------------------------------------------------------------- navigation
$pages = @{
    'NavDash'     = @('PageDash', 'Dashboard', 'Start the bot and watch what it does')
    'NavTasks'    = @('PageTasks', 'Daily tasks', 'Choose what the loop does, or run a task right now')
    'NavBattle'   = @('PageBattle', 'Chapter runs', 'Chapter 42 farming: schedule, devil, skills')
    'NavShop'     = @('PageShop', 'Shop & Camp', 'Guild Store shards and the hatchery')
    'NavSettings' = @('PageSettings', 'Settings', 'Phone connection and loop timing')
}
function Show-Page([string]$nav) {
    foreach ($k in $pages.Keys) { $ui[$pages[$k][0]].Visibility = 'Collapsed' }
    $p = $pages[$nav]
    $ui[$p[0]].Visibility = 'Visible'
    $ui.PageTitle.Text = $p[1]
    $ui.PageHint.Text = $p[2]
    if ($nav -eq 'NavDash') { $ui.BtnSave.Visibility = 'Collapsed' } else { $ui.BtnSave.Visibility = 'Visible' }
    $ui.SavedNote.Text = ''
}
foreach ($k in @($pages.Keys)) {
    $ui[$k].Add_Checked({ param($s, $e) Show-Page $s.Name })
}

# ---------------------------------------------------------------- reordering
function Move-Selected($list, $collection, [int]$delta) {
    $i = $list.SelectedIndex
    if ($i -lt 0) { return }
    $j = $i + $delta
    if ($j -lt 0 -or $j -ge $collection.Count) { return }
    $collection.Move($i, $j)
    $list.SelectedIndex = $j
}

# ---------------------------------------------------------------- events
$ui.BtnStart.Add_Click({ Start-BotProcess 'run' 'Daily loop running' })
$ui.BtnStop.Add_Click({ Stop-Bot })
$ui.BtnChapter.Add_Click({ Start-BotProcess 'chapter 1' 'One chapter 42 run' })
$ui.BtnChapterAll.Add_Click({ Start-BotProcess 'chapters' 'All chapter 42 runs the energy allows' })
$ui.BtnShot.Add_Click({
    $dir = Join-Path $Root 'screenshots'
    if (-not (Test-Path $dir)) { New-Item -ItemType Directory $dir | Out-Null }
    Add-Type -AssemblyName Microsoft.VisualBasic
    $name = [Microsoft.VisualBasic.Interaction]::InputBox('Name for this screenshot (e.g. mystling):', 'Screenshot', 'shot_' + (Get-Date -Format 'HHmmss'))
    $name = ($name.Trim() -replace '[^A-Za-z0-9_\-]', '_')
    if (-not $name) { return }
    $file = 'screenshots\' + $name + '.png'
    Start-BotProcess ('screenshot "' + $file + '"') 'Taking a screenshot'
    Add-Log (Get-Date -Format 'HH:mm:ss') ("Screenshot saved as " + $file) '#7BE495'
})
$ui.BtnSelfTest.Add_Click({ Start-BotProcess 'selftest' 'Self-test: checking every screen' })
$ui.BtnSelfFix.Add_Click({
    $r = [System.Windows.MessageBox]::Show("Run the self-test and recrop the pictures that changed?`nOld pictures are kept in templates\archero2\_old.", 'Self-test + fix', 'YesNo', 'Question')
    if ($r -eq 'Yes') { Start-BotProcess 'selftest fix' 'Self-test: checking and fixing pictures' }
})
$ui.BtnReport.Add_Click({
    $rep = Join-Path $Root 'screenshots\selftest\report.txt'
    if (Test-Path $rep) { Start-Process notepad.exe $rep } else { Show-Error 'No report yet: run the self-test first.' }
})
$ui.BtnFolder.Add_Click({ Start-Process explorer.exe $Root })
$ui.BtnBuild.Add_Click({
    if (Test-BotRunning) { Show-Error 'Stop the bot before rebuilding.'; return }
    Start-Process (Join-Path $Root 'build.bat') -WorkingDirectory $Root
})
$ui.BtnClearLog.Add_Click({ $LogItems.Clear() })
$ui.BtnCheckPhone.Add_Click({ Update-Phone })
$ui.BtnSave.Add_Click({ Save-All })
$ui.SkillUp.Add_Click({ Move-Selected $ui.SkillList $Skills -1 })
$ui.SkillDown.Add_Click({ Move-Selected $ui.SkillList $Skills 1 })
$ui.ShopUp.Add_Click({ Move-Selected $ui.ShopList $Shop -1 })
$ui.ShopDown.Add_Click({ Move-Selected $ui.ShopList $Shop 1 })

# "Run now" buttons inside the task list
$ui.TaskList.AddHandler([System.Windows.Controls.Button]::ClickEvent, [System.Windows.RoutedEventHandler]{
    param($s, $e)
    $btn = $e.OriginalSource
    if ($btn -is [System.Windows.Controls.Button] -and $btn.Tag) {
        Start-BotProcess ('task ' + $btn.Tag) ('Running ' + (Get-Pretty ([string]$btn.Tag)))
        $ui.NavDash.IsChecked = $true
    }
})

# ---------------------------------------------------------------- timers
$timer = New-Object System.Windows.Threading.DispatcherTimer
$timer.Interval = [TimeSpan]::FromMilliseconds(700)
$timer.Add_Tick({
    try { Read-NewLog } catch { }
    if ($script:BotMode -and -not (Test-BotRunning)) {
        Add-Log (Get-Date -Format 'HH:mm:ss') ($script:BotMode + ' - finished') '#8C93B8'
        $script:BotMode = ''
        Update-Status
    }
})

$phoneTimer = New-Object System.Windows.Threading.DispatcherTimer
$phoneTimer.Interval = [TimeSpan]::FromSeconds(20)
$phoneTimer.Add_Tick({ if (-not (Test-BotRunning)) { Update-Phone } })

$window.Add_Closing({
    param($s, $e)
    if (Test-BotRunning) {
        $r = [System.Windows.MessageBox]::Show('The bot is still running. Stop it and close?', 'Archero 2 Bot', 'YesNo', 'Question')
        if ($r -ne 'Yes') { $e.Cancel = $true; return }
        Stop-Bot
    }
    $timer.Stop(); $phoneTimer.Stop()
})

# ---------------------------------------------------------------- go
try { Load-All } catch { Show-Error ("Could not read the settings: " + $_.Exception.Message) }
Update-Status
$window.Add_ContentRendered({ Update-Phone; Read-NewLog })
$timer.Start()
$phoneTimer.Start()
[void]$window.ShowDialog()
