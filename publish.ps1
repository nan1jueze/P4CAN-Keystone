# 一键建库 + 推送（需要先完成 GitHub 认证）
# 用法：
#   .\publish.ps1 -Owner <你的GitHub用户名> -Email <你的邮箱> [-Name P4CAN-Ultra] [-Private]
param(
  [Parameter(Mandatory=$true)][string]$Owner,
  [Parameter(Mandatory=$true)][string]$Email,
  [string]$Name = 'P4CAN-Ultra',
  [switch]$Private
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot

git init -b main | Out-Null
git config user.name  $Owner
git config user.email $Email
git add -A
git commit -m 'feat: P4CAN-Ultra v3.40.2 — 免重启 nr4 + 上电抢发 + 硬件状态/电池只读接口 + 全中文仪表盘' | Out-Null

if (Get-Command gh -ErrorAction SilentlyContinue) {
  $vis = if ($Private) { '--private' } else { '--public' }
  gh repo create "$Owner/$Name" $vis --source . --remote origin --push
  Write-Host "已创建并推送: https://github.com/$Owner/$Name"
} else {
  git remote add origin "https://github.com/$Owner/$Name.git"
  Write-Host '没有 gh CLI。请先在 GitHub 网页上创建空仓库（不要勾 README/.gitignore/LICENSE），然后执行：'
  Write-Host '  git push -u origin main'
}
