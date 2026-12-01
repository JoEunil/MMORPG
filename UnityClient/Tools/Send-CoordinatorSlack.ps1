param(
    [Parameter(Mandatory=$true)][string]$MessageFile,
    [ValidateSet('C0C9VFZMV43','C0CA7BSKN3B')][string]$ChannelId = 'C0C9VFZMV43',
    [ValidatePattern('^\d+\.\d{6}$')][string]$ThreadTs,
    [ValidatePattern('^\d+\.\d{6}$')][string]$UpdateTs,
    [switch]$NewThread
)
$ErrorActionPreference = 'Stop'
$taskBstr = [IntPtr]::Zero
$taskTokens = $null
$taskHeaders = $null
$taskStage = 'load'
$taskSafeError = ''
try {
    if ($NewThread -and ($ThreadTs -or $UpdateTs -or $ChannelId -ne 'C0C9VFZMV43')) {
        throw 'NewThread requires a new work-channel parent.'
    }
    if ($ThreadTs -and $ThreadTs -notmatch '^\d+\.\d+$') { throw 'Invalid thread timestamp.' }
    if ($UpdateTs -and ($UpdateTs -notmatch '^\d+\.\d+$' -or $ThreadTs)) { throw 'Invalid update timestamp.' }
    $taskText = [IO.File]::ReadAllText([IO.Path]::GetFullPath($MessageFile), [Text.Encoding]::UTF8)
    if ([string]::IsNullOrWhiteSpace($taskText) -or $taskText.Length -gt 12000) { throw 'Invalid message length.' }
    $taskTokenPath = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UnityCoordinator/slack-tokens.xml'
    $taskTokens = Import-Clixml -LiteralPath $taskTokenPath
    $taskBstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($taskTokens.BotToken)
    $taskBotToken = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($taskBstr)
    $taskHeaders = @{ Authorization = 'Bearer ' + $taskBotToken }
    $taskStage = 'auth'
    $taskAuth = Invoke-RestMethod -Method Post -Uri 'https://slack.com/api/auth.test' -Headers $taskHeaders -ContentType 'application/json; charset=utf-8' -Body '{}' -TimeoutSec 20
    if (!$taskAuth.ok -or $taskAuth.team_id -ne 'T0C9ECC3GS3' -or $taskAuth.user_id -ne 'U0C9ZRTQ6F8') {
        throw 'Expected Unity Coordinator bot identity was not verified.'
    }
    if ($ChannelId -eq 'C0CA7BSKN3B' -and ($ThreadTs -or $UpdateTs)) { throw 'Completion channel accepts new summaries only.' }
    if ($ThreadTs) {
        $taskStage = 'verify-thread'
        $taskThread = Invoke-RestMethod -Method Get -Uri ('https://slack.com/api/conversations.replies?channel=' + $ChannelId + '&ts=' + $ThreadTs + '&limit=1') -Headers $taskHeaders -TimeoutSec 20
        if (!$taskThread.ok -or !$taskThread.messages -or $taskThread.messages[0].ts -ne $ThreadTs) {
            throw 'The exact Slack parent timestamp was not found; pass it as a quoted string.'
        }
    }
    $taskBody = @{ channel=$ChannelId; text=$taskText; unfurl_links=$false; unfurl_media=$false }
    if ($ThreadTs) { $taskBody.thread_ts = $ThreadTs }
    $taskMethod = 'chat.postMessage'
    if ($UpdateTs) { $taskBody.ts = $UpdateTs; $taskMethod = 'chat.update' }
    $taskJson = $taskBody | ConvertTo-Json -Compress
    $taskStage = $taskMethod
    $taskPosted = Invoke-RestMethod -Method Post -Uri ('https://slack.com/api/' + $taskMethod) -Headers $taskHeaders -ContentType 'application/json; charset=utf-8' -Body ([Text.Encoding]::UTF8.GetBytes($taskJson)) -TimeoutSec 20
    if (!$taskPosted.ok) {
        if ([string]$taskPosted.error -match '^[a-z_]+$') { $taskSafeError = [string]$taskPosted.error }
        throw 'Slack post failed; inspect before retrying an unknown outcome.'
    }
    if ($ThreadTs -and $taskPosted.message.thread_ts -ne $ThreadTs) {
        throw 'Slack returned a different thread; inspect the posted message before retrying.'
    }
    # Work-channel parents are registered automatically; never depend on a manual second step.
    if ($ChannelId -eq 'C0C9VFZMV43' -and !$ThreadTs -and !$UpdateTs) {
        $taskStage = 'register-thread'
        if ([string]$taskPosted.ts -notmatch '^\d+\.\d{6}$') { throw 'Invalid posted parent timestamp.' }
        $taskThreadPath = Join-Path $PSScriptRoot 'SlackReceiver/threads.txt'
        $taskRegistrationMutex = [Threading.Mutex]::new($false, 'Local\UnityCoordinatorSlackThreads')
        $taskRegistrationOwned = $false
        try {
            try { $taskRegistrationOwned = $taskRegistrationMutex.WaitOne(10000) }
            catch [Threading.AbandonedMutexException] { $taskRegistrationOwned = $true }
            if (!$taskRegistrationOwned) { throw 'Thread registry is busy.' }
            $taskThreads = @([IO.File]::ReadAllLines($taskThreadPath) | ForEach-Object { $_.Trim() } | Where-Object { $_ })
            if (@($taskThreads | Where-Object { $_ -notmatch '^\d+\.\d{6}$' }).Count) { throw 'Invalid thread registry.' }
            if ($taskThreads -notcontains [string]$taskPosted.ts) {
                $taskTempPath = $taskThreadPath + '.tmp'
                [IO.File]::WriteAllText($taskTempPath, (($taskThreads + [string]$taskPosted.ts) -join "`n") + "`n", [Text.UTF8Encoding]::new($false))
                [IO.File]::Replace($taskTempPath, $taskThreadPath, [System.Management.Automation.Language.NullString]::Value)
            }
        } finally {
            if ($taskRegistrationOwned) { $taskRegistrationMutex.ReleaseMutex() }
            $taskRegistrationMutex.Dispose()
        }
    }
    [pscustomobject]@{ SenderUserID=$taskAuth.user_id; Channel=$taskPosted.channel; Ts=$taskPosted.ts;
        Link=('https://aiagent-vqu1541.slack.com/archives/' + $taskPosted.channel + '/p' + $taskPosted.ts.Replace('.','')) }
} catch {
    if ($taskStage -eq 'register-thread') {
        Write-Error ('Slack parent was posted at ' + $taskPosted.ts + ' but receiver registration failed. Register this exact parent; do not post a duplicate.') -ErrorAction Continue
        exit 1
    }
    # Do not print HTTP exceptions, response bodies, headers, or credentials.
    Write-Error ('Coordinator bot send failed or outcome unknown. Stage=' + $taskStage + '; API code=' + $taskSafeError + '. Read the channel before retrying; no tokens were logged.') -ErrorAction Continue
    exit 1
} finally {
    if ($taskBstr -ne [IntPtr]::Zero) { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($taskBstr) }
    $taskBotToken = $null
    if ($taskHeaders) { $taskHeaders.Clear() }
    if ($taskTokens -and $taskTokens.BotToken) { $taskTokens.BotToken.Dispose() }
    if ($taskTokens -and $taskTokens.AppToken) { $taskTokens.AppToken.Dispose() }
    $taskTokens = $null
}
