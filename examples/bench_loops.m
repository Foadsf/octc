% bench_loops.m - scalar-heavy loops (where an interpreter is slowest)
tic;
s = 0;
for k = 1:2000000
  s = s + mod(k, 7) * 0.5;
end
n = 0;
x = 0.5;
while n < 1000000
  x = 3.9 * x * (1 - x);
  n = n + 1;
end
v = zeros(1, 200000);
for k = 1:200000
  v(k) = sqrt(k);
end
printf("s=%.1f x=%.6f sum=%.3f\n", s, x, sum(v));
printf("elapsed %.3f s\n", toc);
