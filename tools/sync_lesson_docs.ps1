# sync_lesson_docs.ps1 - copy lesson texts from the NCCL book repo into
# lessons/<NN>_<topic>/README.md and append repo-specific sections
# (file list + verification commands). Lessons 73-76 keep their original
# hand-written READMEs; this script only handles 77-96.
#
# Usage: pwsh -File tools/sync_lesson_docs.ps1   (run from repo root)

$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$book = Join-Path (Split-Path $repo -Parent) 'NCCL\Unit-4'
$bookUrl = 'https://cnb.cool/q.qq/opencamp-c-2026-summer/NCCL/-/blob/master/Unit-4'
$utf8 = [System.Text.UTF8Encoding]::new($false)

# per-lesson verification snippets (default = compile the lesson's tests)
$specialVerify = @{
    93 = @"
### 在本仓验证
	cd ../../nccl-cc && make
	# 本课没有退出码型测试 — 编译一个用 printf 的程序观察输出
	printf 'int main() { printf("count = %d\n", 42); return 0; }' > /tmp/p.c
	./nccl-cc /tmp/p.c > /tmp/p.s
	riscv64-linux-gnu-gcc -march=rv32im -mabi=ilp32 -nostdlib -static /tmp/p.s runtime_rv_io.s runtime_rv.s -o /tmp/p
	qemu-riscv32 /tmp/p        # => count = 42

### 本课文件
	../../nccl-cc/runtime_rv.s     — Linux 平台层: _start / putchar (syscall)
	../../nccl-cc/runtime_rv_io.s  — 平台无关层: print_int / printf
"@
    94 = @"
### 在本仓验证
	cd ../../nccl-cc && make
	make test-arm              # 全量用例跑 ARM 后端 (qemu-arm)
	# 对比同一程序两个后端的输出
	./nccl-cc test/test_josephus.c | head -30
	./nccl-cc -target=arm test/test_josephus.c | head -30

### 本课文件
	../../nccl-cc/codegen_arm.c    — ARMv7 后端 (movw/movt, arm_imm_ok 旋转编码)
	../../nccl-cc/runtime_arm.s    — ARM Linux 平台层
"@
    95 = @"
### 在本仓验证
	cd ../../nccl-cc && make
	make test-all              # 五路全量: rv / arm / a64 / x86 / rv-bare
	make fuzz FUZZ_N=50        # 差分模糊: 随机程序 x 四后端 x gcc 参照

### 本课文件
	../../nccl-cc/test/run_tests.sh — 五路统一 runner (// expect 头驱动)
	../../nccl-cc/test/backends.sh  — 后端矩阵: 汇编/运行方式一张表
	../../nccl-cc/test/invalid/     — 必须被拒绝的负面用例
	../../nccl-cc/fuzz/gen_prog.c   — 随机程序生成器 (UB 按构造排除)
"@
}

Get-ChildItem (Join-Path $repo 'lessons') -Directory | ForEach-Object {
    $n = [int]($_.Name -split '_')[0]
    if ($n -lt 77) { return }   # 73-76 keep hand-written docs

    $src = Join-Path $book "Lesson-$n.md"
    if (-not (Test-Path $src)) { Write-Warning "missing $src"; return }
    $text = [System.IO.File]::ReadAllText($src, $utf8).TrimEnd()

    # repo-specific tail
    $tests = Get-ChildItem $_.FullName -Filter '*.c' | Sort-Object Name
    if ($specialVerify.ContainsKey($n)) {
        $tail = $specialVerify[$n]
    } else {
        $fileLines = ($tests | ForEach-Object { "	$($_.Name)" }) -join "`n"
        $first = $tests[0].Name
        $tail = @"
### 本课文件
$fileLines

### 在本仓验证
	cd ../../nccl-cc && make
	./nccl-cc ../lessons/$($_.Name)/$first > /tmp/t.s
	riscv64-linux-gnu-gcc -march=rv32im -mabi=ilp32 -nostdlib -static /tmp/t.s runtime_rv_io.s runtime_rv.s -o /tmp/t
	qemu-riscv32 /tmp/t; echo `$?
"@
    }

    $out = "$text`n`n---`n`n$tail`n`n> 课文源: [NCCL/Unit-4/Lesson-$n.md]($bookUrl/Lesson-$n.md) — 如有更新以书仓为准`n"
    [System.IO.File]::WriteAllText((Join-Path $_.FullName 'README.md'), $out, $utf8)
    Write-Host "lessons/$($_.Name)/README.md  <=  Lesson-$n.md"
}
