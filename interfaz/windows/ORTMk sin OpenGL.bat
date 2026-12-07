@echo off
rem Abre O_RTMk sin OpenGL (vista 3D dibujada por la CPU).
rem Usar si ORTMk.exe se queda en "Iniciando..." (equipos sin tarjeta grafica o maquinas virtuales).
set ORTMK_3D=pintor
start "" "%~dp0ORTMk.exe"
