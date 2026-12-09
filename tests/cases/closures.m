1;
% closures.m - function handles and anonymous functions
function y = apply_twice(f, x)
  y = f(f(x));
end
function r = square(x)
  r = x .^ 2;
end
a = 3;
addA = @(x) x + a;
a = 100;
disp(addA(1))
sq = @square;
disp(sq(4))
disp(apply_twice(@(x) x * 2, 5))
disp(apply_twice(sq, 3))
f = @(x, y) x .* y + 1
g = @sin;
printf("%.4f\n", g(pi / 2));
disp(func2str(f))
disp(func2str(g))
h = @(v) sum(v .^ 2);
disp(h([1 2 3]))
compose = @(f1, f2) @(x) f1(f2(x));
inc = @(x) x + 1;
dbl = @(x) x * 2;
k = compose(inc, dbl);
disp(k(5))
vals = arrayfun(@(t) t ^ 2, 1:4)
names = cellfun(@(s) [s '!'], {'hi', 'yo'}, 'UniformOutput', false)
disp(feval(@plus, 2, 3))
disp(feval('square', 6))
fs = {@sin, @cos, @(x) x};
for i = 1:numel(fs)
  printf("%.3f ", fs{i}(0));
end
printf("\n");
[m, i] = max([3 9 2]);
printf("%d at %d\n", m, i);
mm = @() max([4 1 7]);
[mv, mi] = mm();
printf("%d %d\n", mv, mi);
counter = 0;
add_to = @(n) counter + n;
disp(add_to(5))
disp(is_function_handle(add_to))
disp(class(add_to))
q = @(varargin) numel(varargin);
disp(q(1, 2, 3))
