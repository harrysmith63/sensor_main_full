Import("env")  # Импортируем объект `env` из среды PlatformIO

def erase_flash_before_upload(source, target, env):
    print("Стирание всей флеш-памяти...")
    env.Execute("$PYTHONEXE $UPLOADER --chip esp8266 erase_flash")  # Для ESP32 замените на --chip esp32

# Добавляем действие перед загрузкой прошивки
env.AddPreAction("upload", erase_flash_before_upload)
