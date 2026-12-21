// classic algorithms: loops, recursion, matrix manipulation
mode(0)
function r = fact(n)
    if n <= 1 then
        r = 1;
    else
        r = n * fact(n - 1);
    end
endfunction
function p = sieve(n)
    isp = ones(1, n) == 1;
    isp(1) = %f;
    for k = 2:floor(sqrt(n))
        if isp(k) then
            isp(k*k:k:n) = %f;
        end
    end
    p = find(isp);
endfunction
function [v, swaps] = bubble(v)
    n = length(v);
    swaps = 0;
    done = %f;
    while ~done do
        done = %t;
        for i = 1:n-1
            if v(i) > v(i+1) then
                v([i, i+1]) = v([i+1, i]);
                swaps = swaps + 1;
                done = %f;
            end
        end
    end
endfunction
function g = mygcd(a, b)
    while b <> 0
        [a, b] = (b, modulo(a, b));
    end
    g = a;
endfunction
function hanoi(n, a, b, c)
    if n == 0 then return; end
    hanoi(n - 1, a, c, b);
    mprintf("move disk %d from %s to %s\n", n, a, c);
    hanoi(n - 1, b, a, c);
endfunction
function [x, it] = newton(f, df, x0, tol)
    x = x0;
    for it = 1:100
        dx = f(x) / df(x);
        x = x - dx;
        if abs(dx) < tol then break, end
    end
endfunction
fact(10)
p = sieve(60)
[v, s] = bubble([5 2 9 1 5 6])
hanoi(2, "A", "B", "C")
deff("y=f(x)", "y=x^3-2*x-5");
deff("y=df(x)", "y=3*x^2-2");
[r, it] = newton(f, df, 2, 1e-12)
// Fibonacci numbers and the golden ratio
fib = [1 1];
while length(fib) < 15, fib($+1) = fib($) + fib($-1); end
fib
fib($)/fib($-1)
// Pascal's triangle
T = zeros(6, 6);
T(:, 1) = 1;
for i = 2:6, for j = 2:i, T(i, j) = T(i-1, j-1) + T(i-1, j); end, end
T
// collatz
n = 27; steps = 0;
while n ~= 1
    if modulo(n, 2) == 0 then n = n / 2; else n = 3*n + 1; end
    steps = steps + 1;
end
steps
// count words
words = ["the" "cat" "the" "dog" "a" "cat" "the"];
[u, k, kk, nb] = unique(words);
for i = 1:size(u, "*")
    mprintf("%-5s%d\n", u(i), nb(i));
end
A = matrix(1:12, 3, 4);
B = A(:, [1 3])' * A(:, [2 4])
trace(A(1:3, 1:3))
s = 0;
for c = A, s = s + max(c); end
s
