# 数学函数

[语法帮助](README.md) · [内置函数速查](builtins.md)

在项目根目录运行 `./build/daoyu demo/math.法` 查看[数学示例](../demo/math.法)。

道语的基础数学函数使用 C++ 标准库 `<cmath>`，在各平台上都可以直接按函数名调用。参数可以是整数或浮点数。计算结果通常是双精度浮点数，`abs` 对整数保留任意精度，分类函数返回布尔值。

```text
输出 abs(-3), sqrt(9), pow(2, 10)
输出 ceil(-1.2), floor(-1.2)
输出 sin(0), cos(0), log2(8)
输出 fma(x = 2, y = 3, z = 4)
```

依次输出 `3 3.0 1024.0`、`-1.0 -2.0`、`0.0 1.0 3.0` 和 `10.0`。三角函数的角度单位是弧度。`atan2(y, x)` 的纵坐标在前，`fma(x, y, z)` 对乘加结果只做一次舍入。

| 用途 | 函数 |
| --- | --- |
| 绝对值、根与幂 | `abs(x)`、`fabs(x)`、`sqrt(x)`、`cbrt(x)`、`pow(x, y)`、`hypot(x, y)` |
| 取整 | `ceil(x)`、`floor(x)`、`round(x)`、`trunc(x)` |
| 余数、差与极值 | `fmod(x, y)`、`remainder(x, y)`、`fdim(x, y)`、`fmin(x, y)`、`fmax(x, y)` |
| 三角与反三角 | `sin(x)`、`cos(x)`、`tan(x)`、`asin(x)`、`acos(x)`、`atan(x)`、`atan2(y, x)` |
| 双曲与反双曲 | `sinh(x)`、`cosh(x)`、`tanh(x)`、`asinh(x)`、`acosh(x)`、`atanh(x)` |
| 指数与对数 | `exp(x)`、`exp2(x)`、`expm1(x)`、`log(x)`、`log10(x)`、`log2(x)`、`log1p(x)` |
| 误差与伽马 | `erf(x)`、`erfc(x)`、`tgamma(x)`、`lgamma(x)` |
| 浮点操作 | `fma(x, y, z)`、`copysign(x, y)`、`nextafter(x, y)`、`ldexp(x, exp)`、`scalbn(x, exp)` |
| 浮点分类 | `isfinite(x)`、`isnan(x)`、`isinf(x)`、`isnormal(x)`、`signbit(x)` |

`ldexp` 和 `scalbn` 的第二个参数是整数。`nan()` 显式生成 NaN，`isnan(nan())` 返回 `阳`。计算结果超出范围或定义域时，解释器报告错误，可以用 `渡/劫` 捕获。

## C++17 特殊函数

特殊函数的可用性取决于编译时使用的 C++ 标准库。当标准库定义了 `__cpp_lib_math_special_functions` 且其值至少为 `201603L` 时，道语会注册以下函数。

| 用途 | 函数 |
| --- | --- |
| 贝塞尔与诺伊曼 | `cyl_bessel_j(nu, x)`、`cyl_bessel_i(nu, x)`、`cyl_bessel_k(nu, x)`、`cyl_neumann(nu, x)`、`sph_bessel(n, x)`、`sph_neumann(n, x)` |
| 多项式 | `legendre(n, x)`、`assoc_legendre(n, m, x)`、`sph_legendre(n, m, x)`、`laguerre(n, x)`、`assoc_laguerre(n, m, x)`、`hermite(n, x)` |
| 椭圆积分 | `comp_ellint_1(k)`、`comp_ellint_2(k)`、`comp_ellint_3(k, nu)`、`ellint_1(k, phi)`、`ellint_2(k, phi)`、`ellint_3(k, nu, phi)` |
| 其他 | `beta(x, y)`、`expint(x)`、`riemann_zeta(x)` |

阶数 `n`、`m` 取 0 到 100000 的整数。可用 `legendre(2, 0)` 验证，结果为 `-0.5`。
