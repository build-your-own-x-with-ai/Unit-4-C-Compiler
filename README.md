# C 语言训练营 Unit 4 — C Compiler

> 用 C 语言实现一个类 C 语言的编译器：一棵 AST，四个后端（RISC-V / ARM / AArch64 / x86-64），
> 五个运行环境（含无操作系统的裸机），最终编译约瑟夫环程序并在所有环境得到同一答案。

编译器源码位于 [`nccl-cc/`](./nccl-cc/) 目录，采用增量式构建——每课增加一个语言特性。
每课目录含完整课文（与 [NCCL 书仓](https://cnb.cool/q.qq/opencamp-c-2026-summer/NCCL) Unit-4 同步）+ 本课测试 + 验证命令。

## 🚀 快速开始

```bash
cd nccl-cc
make                # 构建编译器 (gcc -Wall, 0 警告)
make test           # RISC-V 后端 40 用例 (qemu-riscv32)
make test-all       # 五路全量: rv / arm / a64 / x86 / rv-bare
make fuzz           # 差分模糊: 随机程序 × 四后端 × gcc 参照
```

## 🎯 能力矩阵

| 后端 | 数据模型 | 运行方式                        | 测试      |
| ---- | -------- | ------------------------------- | --------- |
| rv32 | ILP32    | qemu-riscv32 / qemu-system 裸机 | 40 × 2 路 |
| arm  | ILP32    | qemu-arm                        | 40        |
| a64  | LP64     | qemu-aarch64                    | 40        |
| x64  | LP64     | 本机直跑                        | 40        |

语言子集：int/char/指针/数组/struct/enum、全部控制流、函数与递归、
`#define`/`#include`/`#ifdef`、sizeof/三元/switch/复合赋值/自增自减、printf 桩。

## 📚 练习题列表

73. [**73_return_constant** - 返回常量编译器](./lessons/73_return_constant/)
74. [**74_unary_operators** - 一元运算](./lessons/74_unary_operators/)
75. [**75_binary_arithmetic** - 二元算术](./lessons/75_binary_arithmetic/)
76. [**76_comparison_logic** - 比较与逻辑运算](./lessons/76_comparison_logic/)
77. [**77_local_variables** - 局部变量](./lessons/77_local_variables/)
78. [**78_assignment** - 赋值表达式](./lessons/78_assignment/)
79. [**79_if_else** - 条件分支](./lessons/79_if_else/)
80. [**80_while_for** - 循环语句](./lessons/80_while_for/)
81. [**81_do_while_break** - 循环控制](./lessons/81_do_while_break/)
82. [**82_function_definitions** - 函数定义](./lessons/82_function_definitions/)
83. [**83_function_parameters** - 函数参数](./lessons/83_function_parameters/)
84. [**84_recursive_programs** - 递归验证](./lessons/84_recursive_programs/)
85. [**85_global_variables** - 全局变量](./lessons/85_global_variables/)
86. [**86_char_strings** - 字符与字符串](./lessons/86_char_strings/)
87. [**87_arrays** - 数组](./lessons/87_arrays/)
88. [**88_pointers** - 指针](./lessons/88_pointers/)
89. [**89_pointer_arithmetic** - 指针运算](./lessons/89_pointer_arithmetic/)
90. [**90_bubble_sort** - 冒泡排序验证](./lessons/90_bubble_sort/)
91. [**91_struct_support** - 结构体](./lessons/91_struct_support/)
92. [**92_preprocessor** - 预处理器集成](./lessons/92_preprocessor/)
93. [**93_stdlib_stubs** - 标准库桩](./lessons/93_stdlib_stubs/)
94. [**94_arm_backend** - ARM 后端](./lessons/94_arm_backend/)
95. [**95_cross_compilation** - 交叉编译集成](./lessons/95_cross_compilation/)
96. [**96_josephus_ring_final** - 约瑟夫环终极验证](./lessons/96_josephus_ring_final/)
