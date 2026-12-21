// without mode(0) only explicit output appears, as with scilab-cli -f
x = 5
y = [1 2 3]
disp(x)
mprintf("%d\n", sum(y));
function show(v)
    v
    disp(v * 2)
endfunction
show(4)
mode(0)
x
