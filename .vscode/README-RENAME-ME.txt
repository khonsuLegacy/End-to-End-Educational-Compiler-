These three files belong in a folder named ".vscode" at the top of the project.

The remote file bridge refuses to write into a .vscode folder (it is a
protected location), so they were delivered here instead.

To use them, from this project's top folder run:

    ren vscode-config .vscode

or in PowerShell:

    Rename-Item vscode-config .vscode

They are optional. They give VS Code:
  tasks.json     - build / test tasks (Ctrl+Shift+B builds, Ctrl+Shift+P > Run Test Task)
  launch.json    - debug configurations for educ_server, educc and each test binary
  settings.json  - C++17, include paths, and .edu files highlighted as C
