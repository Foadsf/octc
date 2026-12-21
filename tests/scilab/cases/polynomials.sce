mode(0)
s = poly(0, "s")
p = 1 + 2*s + s^2
q = poly([1 2 3], "x", "coeff")
r = poly([1 2 3], "x")
roots(p)
roots(r)
coeff(p)
degree(r)
horner(p, 2)
horner(p, [1 2; 3 4])
derivat(r)
p * (s - 1)
p - p
p == p
[rem, quo] = pdiv(s^3 + 2, s + 1)
varn(p)
h = (1 + s) / (1 + s + s^2)
h.num
h.den
h + 1/s
h * h
1/h
(s^2 - 1)/(s - 1)
horner(h, 2)
derivat(1/s)
M = [s, 1; 0, s + 1]
det(M)
M * M
inv(M)
M(1, 1)
size(M)
G = syslin("c", 1, s^2 + 0.5*s + 1)
sl = syslin("c", [0 1; -1 -0.5], [0; 1], [1 0])
sl.A
spec(sl.A)
ss2tf(sl)
gcd([s^2 - 1, s - 1])
sum(coeff(r))
string(p)
typeof(h)
