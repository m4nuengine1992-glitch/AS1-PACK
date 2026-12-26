@echo off
setlocal
rem Compatibility entry point: all DSP probes are built through the repository CMake graph.
call "%~dp0run_checks.cmd"
exit /b %errorlevel%
