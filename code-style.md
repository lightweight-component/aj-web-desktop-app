# 代码风格约束

## C++

- 使用驼峰命名。类、结构体和类型别名使用大驼峰（PascalCase），函数、方法和变量使用小驼峰（camelCase）。外部 API 名称保留原样。
- 花括号采用 Java 常见的 K&R 风格。左花括号跟在声明或控制语句的同一行，右花括号另起一行。不采用 Allman 风格。
- 用一个空行分隔独立的 `if` 语句和相邻的逻辑段，保持 `if / else if / else` 链连续。同一代码块内，`return` 前有其他语句时，在它上方留一个空行。若 `return` 是该块的唯一语句，或直接受无花括号的 `if` 控制，则紧跟上一行。说明某条语句的注释与该语句放在一起。
- if、for、while 等语句只有一行代码，不须加花括号

```cpp
class BrowserWindow {
public:
    bool openPage(const char *path) {
        if (!path)
            return false;

        if (!loadPage(path))
            return false;

        setVisible(true);

        return true;
    }

    void setVisible(bool isVisible) {
        if (isVisible) {
            showWindow();
        }
    }

private:
    bool loadPage(const char *path);
    void showWindow();
};
```
