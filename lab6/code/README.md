# Lab6 进程调度

完成前序依赖迁入、调度框架、Round Robin 和 Stride 三个必做模块。默认调度器为 Stride，默认用户程序为 priority。提交目录为 lab6/code 与 lab6/report。按历史要求由用户自己在虚拟机验证、提交到小组仓库 main 分支。

| 部分 | 完成者 | 对应标记 |
| --- | --- | --- |
| 调度框架与配套接口 | 2411241 宋坤远 | lab6 function1、function1-1、function1-2 |
| Round Robin | 2410949 何翔 | lab6 function2 |
| Stride | 2413121 林科融 | lab6 function3 |

前序实验的函数标记及署名继续保留。Challenge 的其他调度器、CFS 不在本次必做实现范围内。

## 虚拟机运行

进入解压后的 lab6/code：

```bash
make clean
make -j2
make qemu
```

应看到 `sched class: stride_scheduler`，priority 创建五个子进程、设置权重、输出 acc，最后输出 `init check memory pass.`，并停在单个 `K>` 等待输入。Ctrl+A 然后 X 退出 QEMU。

```bash
make grade
```

沿用 Lab5 的 Python 评分驱动方式：在 `/tmp/lab6_grade` 副本注入原配测试，读取原 `tools/grade.sh` 的条件和分值，运行 priority。评分上限为 **60**（10+10+30+10），用户虚拟机已实测四项全部OK，总分60/60，截图见../report/images/03_grade.png。日志保留为 `/tmp/lab6_grade/.priority.log` 和 `.priority.build.log`。再次评分会重建该目录，请先备份日志。`LAB6_TIMEOUT=120 make grade` 可增加超时。

原评分检查两种调度类的接口及 priority 的正常运行，但没有计算 CPU 比例；即使评分满分，也应比较实际 acc。

如果安装的是 `riscv64-linux-gnu-` 工具链，在每条 make 命令后加 `GCCPREFIX=riscv64-linux-gnu-`。

## 切换 RR

```bash
make clean
make -j2 SCHED=rr
make qemu SCHED=rr
make grade SCHED=rr
```

应看到 `sched class: RR_scheduler`。同负载下各子进程的 acc 应接近，RR 不按 lab6_priority 分配份额。

切回 Stride：

```bash
make clean
make -j2 SCHED=stride
make qemu SCHED=stride
```

切换算法或工具链前必须 clean；普通 make 不根据变量变化自动判定旧对象失效。不要把不同 SCHED 值用于同一轮构建。

## 检查范围

已完成47个C文件RV64语法检查、注入评分后的48个C文件语法检查，以及调度器宿主侧逻辑检查（原配断言、RR顺序、斜堆一致性、32位回绕、零和超大权重、新进程入队）。这些检查不执行RISC-V异常入口、真实时钟、地址空间切换和内核镜像。

本机没有RISC-V GNU工具链与QEMU；用户虚拟机随后已确认完整链接、镜像生成、QEMU启动及课程评分60/60。真实截图已收入报告。原配priority的实际acc已补入报告；RR活动策略下的QEMU运行现象待补充。


## 虚拟机反馈修复

若此前版本链接出现undefined reference to kernel_execve_ret，请覆盖更新后的kern/process/entry.S，重新make clean与make。该文件已补齐Lab5用户态首次返回所需的汇编入口。

若出现File ... has modification time ... in the future，先停止make，在本目录执行：

```bash
make clean
find . -type f -exec touch {} +
make -j2
```

更新后的完整包已包含此入口。用户回传已确认此次修复后链接成功并通过课程评分60/60。


## 原配priority运行结果

Stride下实际acc为392000、608000、804000、1008000、1208000，归一化约1、1.55、2.05、2.57、3.08，计数随权重增加。报告已记录有限窗口下的偏差、正常退出和内存检查通过，不将结果写为精确比例。

题目要求描述RR在QEMU中的调度现象，可使用原配程序运行一次：

```bash
make clean
make build-priority SCHED=rr
make qemu SCHED=rr
```

该次应显示RR_scheduler；实际运行输出待回传后补入报告，不按源码预期编造结果。
