# Logs the CPU clock and the battery about once a second, until stopped (Windows' own counters, no admin rights):
# clock as % of the base clock (all cores, the fastest core), base MHz, load %, Windows' performance limit %,
# battery charge % and status (1 on battery, 2 on mains).
param([string]$Out = "user_data\logs\cpu_clocks.csv")
"time,clock_pct_of_base,fastest_core_pct,base_mhz,load_pct,limit_pct,battery_pct,battery_status" | Out-File -FilePath $Out -Encoding ascii
$base = (Get-CimInstance Win32_Processor | Select-Object -First 1).MaxClockSpeed
while ($true) {
  try {
    $all = @(Get-CimInstance Win32_PerfFormattedData_Counters_ProcessorInformation -ErrorAction Stop)
    $total = $all | Where-Object { $_.Name -eq '_Total' }
    $fast = ($all | Where-Object { $_.Name -notlike '*_Total' } | Measure-Object PercentProcessorPerformance -Maximum).Maximum
    $b = Get-CimInstance Win32_Battery -ErrorAction SilentlyContinue | Select-Object -First 1
    "{0},{1},{2},{3},{4},{5},{6},{7}" -f (Get-Date).ToString("HH:mm:ss"), $total.PercentProcessorPerformance, $fast, $base, $total.PercentProcessorUtility, $total.PercentPerformanceLimit, $b.EstimatedChargeRemaining, $b.BatteryStatus | Out-File -FilePath $Out -Append -Encoding ascii
  } catch { }
  Start-Sleep -Milliseconds 700
}
