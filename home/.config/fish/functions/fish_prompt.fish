function fish_prompt
    set_color FFDD4A
    echo -n "> "
    set_color a3d977
    echo -n (whoami)
    set_color normal
    echo -n "@"
    set_color 3d8a6a
    echo -n (hostname)
    set_color normal
    echo -n ":"
    set_color a3d977
    echo -n (prompt_pwd)
    set_color normal
    printf "%s" "\$ "
end
