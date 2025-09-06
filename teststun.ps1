# Test UDP connectivity (Windows 10/11)
Test-NetConnection -ComputerName stun.l.google.com -Port 19302 -InformationLevel Detailed

# Or force UDP test
$udpClient = New-Object System.Net.Sockets.UdpClient
try {
    $udpClient.Connect("stun.l.google.com", 19302)
    Write-Host "✓ UDP connection to stun.l.google.com:19302 successful" -ForegroundColor Green
    $udpClient.Close()
} catch {
    Write-Host "✗ UDP connection failed: $($_.Exception.Message)" -ForegroundColor Red
}
