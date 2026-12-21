// numerical methods; results are rounded because the last digits depend on the algorithm
mode(0)
function dy = decay(t, y), dy = -2 * y; endfunction
function dy = pend(t, y, w), dy = [y(2); -w^2 * y(1)]; endfunction
t = 0:0.5:2;
y = ode(1, 0, t, decay);
round(y * 1e4) / 1e4
y = ode([1; 0], 0, [0 %pi/2 %pi], list(pend, 1));
round(y * 1e3) / 1e3
function y = quadr(x), y = x^2 - 2; endfunction
round(fsolve(1, quadr) * 1e6) / 1e6
function y = sys2(x), y = [x(1) + x(2) - 3; x(1) * x(2) - 2]; endfunction
r = fsolve([0; 5], sys2);
round(gsort(r) * 1e6) / 1e6
k = 2;
round(integrate("x^2 * k", "x", 0, 3) * 1e6) / 1e6
round(intg(0, %pi, sin) * 1e6) / 1e6
function [f, g, ind] = cost(x, ind)
    f = (x(1) - 1)^2 + 10 * (x(2) + 2)^2;
    g = [2 * (x(1) - 1); 20 * (x(2) + 2)];
endfunction
[fo, xo] = optim(cost, [0; 0]);
round(xo * 1e5) / 1e5
interp1([1 2 3], [10 20 30], [1.5 2.5])
interpln([0 1 2; 0 10 40], [0.5 1.5])
p = polyfit(0:4, [1 3 5 7 9], 1);
round(p * 1e6) / 1e6
x = 0:4; y = [0 1 4 9 16];
d = splin(x, y);
round(interp(2.5, x, y, d) * 1e6) / 1e6
inttrap(x, y)
f = fft([1 2 3 4])
round(real(ifft(f)))
convol([1 2 3], [1 1])
J = numderivative(quadr, 3);
round(J * 1e4) / 1e4
primes(30)
factor(360)
gcd([12 18]), lcm([4 6])
gamma(5), erf(0), beta(2, 3)
floor(-2.5), ceil(-2.5), round(-2.5), fix(-2.5), int(2.7)
modulo(-7, 3), pmodulo(-7, 3)
diff([1 4 9 16])
cross([1 0 0], [0 1 0])
