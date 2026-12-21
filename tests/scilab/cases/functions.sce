// arguments, defaults, scoping, several outputs, functions as values
mode(0)
function varargout = many(varargin)
    [lhs, rhs] = argn();
    mprintf("lhs=%d rhs=%d\n", lhs, rhs);
    for i = 1:lhs
        varargout(i) = varargin(i) * 10;
    end
endfunction
function y = withdefault(x, k)
    if ~exists("k", "local") then
        k = 2;
    end
    y = x * k;
endfunction
function [s, p] = sumprod(a, b)
    s = a + b;
    if argn(1) > 1 then p = a * b; end
endfunction
function y = outer(x)
    function z = inner(t)
        z = t + shift;
    endfunction
    shift = 100;
    y = inner(x) + inner(2 * x);
endfunction
function counter()
    global count
    count = count + 1;
endfunction
function r = compose(f, g, x)
    r = f(g(x));
endfunction
function r = apply(f, varargin)
    r = f(varargin(:));
endfunction
[a, b, c] = many(1, 2, 3)
many(4)
withdefault(5)
withdefault(5, 3)
withdefault(k = 10, x = 1)
[s, p] = sumprod(3, 4)
sumprod(3, 4)
outer(1)
global count
count = 0;
for i = 1:3, counter(); end
count
compose(sqrt, abs, -16)
apply(max, 3, 8, 5)
apply(modulo, 17, 5)
deff("[u, v] = polar2(x, y)", ["u = sqrt(x^2 + y^2)"; "v = atan(y, x)"])
[m, ang] = polar2(3, 4)
f = polar2;
f(6, 8)
typeof(f)
offset = 7;
function y = usescaller(x), y = x + offset; endfunction
usescaller(1)
function y = changes(x), offset = x; y = offset; endfunction
changes(50);
offset
feval(1:4, cos)
execstr("q = 5; w = q^2");
w
ierr = execstr("error(""oops"")", "errcatch")
lasterror()
isdef("q")
isdef("undefined_name")
clear q
isdef("q")
