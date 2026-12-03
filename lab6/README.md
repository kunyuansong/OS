# Lab6 提交目录

code/为源码，report/为Markdown报告、完整提示词和真实截图目录。完整编译、算法切换和评分说明见code/README.md。默认Stride与priority程序，三部分已按历史成员署名。

在虚拟机解压后：

```bash
cd lab6/code
make clean
make -j2
make qemu
# Ctrl+A，再X退出
make grade
```

程序逻辑及本地静态检查已完成；用户虚拟机已确认GNU链接、镜像生成、QEMU启动以及课程评分60/60。编译、启动和评分真实截图已收入报告；原配priority实际acc已补入报告，其短测比例未接近理论权重；题目要求的RR运行现象待补充。
