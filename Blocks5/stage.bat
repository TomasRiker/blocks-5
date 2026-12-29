IF EXIST stage RMDIR /S /Q stage
IF NOT EXIST stage MKDIR stage
COPY "Blocks 5 Website.url" stage
COPY "Scherfgen-Software Website.url" stage
COPY ..\Release\blocks5.exe stage
COPY data.zip stage
COPY "Donate (de).url" stage
COPY "Donate (en).url" stage
COPY OpenAL32.dll stage
COPY ..\Release\pwencrypt.exe stage
COPY readme-de.txt stage
COPY readme-en.txt stage
COPY changelog-de.txt stage
COPY changelog-en.txt stage
COPY ..\LICENSE.txt stage
COPY legal-de.html stage
COPY legal-en.html stage
MKDIR stage\licenses
COPY licenses\bsd.txt stage\licenses
COPY libs\openal-soft-1.25.2\COPYING "stage\licenses\OpenAL Soft.txt"
COPY libs\sdl-1.2.15\COPYING stage\licenses\SDL.txt
COPY libs\shine\COPYING stage\licenses\shine.txt
COPY ..\Release\showuserdir.exe stage
COPY "Blocks 5 (fullscreen mode).bat" stage
COPY "Blocks 5 (windowed mode).bat" stage
MKDIR stage\levels
COPY levels\example01.xml stage\levels
COPY levels\example02.xml stage\levels
COPY levels\readme.txt stage\levels
MKDIR stage\levels\campaigns
COPY levels\campaigns\blocks.zip stage\levels\campaigns
COPY levels\campaigns\readme.txt stage\levels\campaigns
MKDIR stage\levels\skins
COPY levels\skins\blocks_01.zip stage\levels\skins
COPY levels\skins\blocks_02.zip stage\levels\skins
COPY levels\skins\blocks_03.zip stage\levels\skins
COPY levels\skins\blocks_04.zip stage\levels\skins
COPY levels\skins\space.zip stage\levels\skins
COPY levels\skins\readme.txt stage\levels\skins
MKDIR stage\screenshots
COPY screenshots\readme.txt stage\screenshots
MKDIR stage\videos
COPY videos\readme.txt stage\videos
