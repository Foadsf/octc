% chained indexing on arbitrary expressions
Z = magic(4);
v = [true false true false; false true false false; true true false false; false false false true];
a = Z.'(2)
b = Z'(:)'
c = magic(4)(2,:)
d = magic(5)(end, end)
k = [3 1 4 1 5 9 2 6];
e = diff(k)(end)
f = @(x) x * 2;
g = f(3)(1)
s.a(3).b = 7;
h = s.a(3).b
m = {1,2,3}{2}
n = {10,20,30}{end}
p = numel(num2str(pi)(1:4))
q = size(zeros(3,4))(2)
r = k(k > 2)(2)
w = Z(2:3, 1:2)(:, 1).'
last = [true false true];
t = diff([1 3 6 10 15])(~last(1:end-1))
x = [1 2 3]';
y = x'(end)
u = {@sin, @cos}{2}(0)
z = struct('q', {{4,5,6}}).q{3}
mm = magic(4)(2:3,:)(1,:)
ms = 'hello world'(7:end)
fprintf('%d\n', Z.'(1,:)(3));
