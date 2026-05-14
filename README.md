# 基于Qt的OCR智能识别与文本纠错系统

一个功能强大的OCR文字识别与AI文本纠错系统，基于Qt框架开发，集成PaddleOCR引擎和DeepSeek AI纠错功能。

## 功能特性

- 图像输入与预处理（支持6种预处理策略）
- OCR文字识别（多模型支持）
- AI文本纠错（DeepSeek API集成）
- 数据存储与管理（MySQL数据库）
- 用户交互界面（现代化深色主题UI）

## 技术栈

- **前端框架**: Qt 5.15.2 (C++)
- **OCR引擎**: PaddleOCR
- **AI纠错**: DeepSeek API
- **数据库**: MySQL
- **开发环境**: Windows 10/11, Visual Studio 2019

## 项目结构

```
qt_ocr_deepseek/
├── main.cpp                 # 主程序入口
├── mainwindow.h/cpp         # 主窗口类
├── imagepreprocessor.h/cpp  # 图像预处理模块
├── authdialog.h/cpp         # 认证对话框
├── paddle/                  # PaddleOCR相关模块
│   ├── config.h/cpp         # 配置管理
│   ├── ocr_det.h/cpp        # 文本检测
│   ├── ocr_rec.h/cpp        # 文本识别
│   ├── ocr_cls.h/cpp        # 文本方向分类
│   └── ...
└── thesis_figures_ch3.html  # 论文配图（第3章）
```

## 核心功能

### 1. 图像预处理

系统提供6种预处理策略，自动选择最优方案：
- 原图策略
- 原图放大策略（1.5-2.5倍）
- 手写增强策略（Gamma + CLAHE + 锐化）
- 二值化增强策略（自适应阈值）
- 对比度增强策略（CLAHE + 反色二值）
- 边缘增强策略（Sobel边缘检测）

### 2. OCR识别

- 支持多种语言识别（中文、英文等）
- 自动语言检测
- 多模型智能切换
- 置信度评估

### 3. AI文本纠错

- 集成DeepSeek API进行文本纠错
- 自动格式化整理
- 摘要生成功能
- 对话历史管理

### 4. 数据管理

- OCR记录存储
- 历史查询
- 离线队列处理
- 日志记录

## 编译说明

### 环境要求

- Qt 5.15.2 或更高版本
- Visual Studio 2019 (MSVC编译器)
- OpenCV 4.x
- PaddleOCR推理库
- MySQL Connector/C++

### 编译步骤

1. 使用Qt Creator打开项目文件
2. 配置编译套件（MSVC2019 64-bit）
3. 构建项目（Release模式）
4. 运行生成的可执行文件

## 使用说明

### 基本使用

1. 启动应用程序
2. 点击"选择图片"或拖拽图片到界面
3. 系统自动执行OCR识别
4. 点击"AI纠错"进行文本纠错
5. 查看历史记录或导出结果

### 配置说明

编辑配置文件设置API密钥和数据库连接：

```json
{
  "deepseek_api_key": "your-api-key",
  "mysql_host": "localhost",
  "mysql_port": 3306,
  "mysql_user": "root",
  "mysql_password": "password",
  "mysql_database": "ocr_system"
}
```

## 界面截图

- 现代化深色主题设计
- 左侧导航栏 + 右侧内容区布局
- 支持图片预览和结果对比
- 实时状态反馈

## 开发文档

详细的系统设计文档请参考：
- [第3章配图](thesis_figures_ch3.html) - 系统架构与功能模块图示

## 许可证

本项目仅供学习和研究使用。

## 作者

- 项目名称: 基于Qt的OCR智能识别与文本纠错系统
- 开发时间: 2026年

## 致谢

- PaddleOCR团队提供的OCR引擎
- DeepSeek提供的AI纠错API
- Qt框架提供的跨平台GUI解决方案

## 联系方式

如有问题或建议，欢迎通过以下方式联系：
- 提交Issue
- 发送Pull Request

---

**注意**: 本系统需要有效的API密钥和数据库配置才能正常运行。