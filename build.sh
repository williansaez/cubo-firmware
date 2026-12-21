E=$HOME/.espressif/python_env/idf5.4_py3.11_env
"$E/bin/python" --version || exit 1
export IDF_PYTHON_ENV_PATH=$E PATH="$E/bin:$PATH"
. $HOME/esp/esp-idf-v5.4.2/export.sh > env.log 2>&1 || { tail -8 env.log; exit 1; }
touch cfg.log; idf.py build > build.log 2>&1; echo "exit $?"
grep -hE 'error|Error|warning:' cfg.log build.log | head -20; tail -4 build.log
esptool.py image_info --version 2 build/sonda.bin 2>&1 | tail -40
