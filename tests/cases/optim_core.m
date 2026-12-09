% optimset/optimget, mad, rng, sumsq, size_equal, resize, mat2cell, cstrcat, compare_versions, isna, subsasgn
o = optimset('tolfun', 1e-8, 'MaxIter', 50);
disp(fieldnames(o)')
printf('%g %d\n', o.TolFun, o.MaxIter);
o2 = optimset(o, 'Display', 'off');
printf('%s %g\n', o2.Display, optimget(o2, 'TolFun'));
printf('%g\n', optimget(o2, 'tolx', 0.5));
o3 = optimset(o2, optimset('MaxIter', 7));
printf('%d %s\n', o3.MaxIter, o3.Display);
printf('%d\n', isempty(optimget(struct(), 'TolX')));
d = optimset('fminsearch');
printf('%s %g\n', d.Display, d.TolX);
printf('%.10g %.10g\n', mad([1 2 3 4 100]), mad([1 2 3 4 100], 1));
disp(mad([1 5; 2 9; 7 3]))
disp(mad([1 5; 2 9; 7 3], 0, 2))
rng(42);
a = rand(1, 3);
rng(42, 'twister');
b = rand(1, 3);
printf('%d %.15g\n', isequal(a, b), a(1));
s = rng;
printf('%s %d\n', s.Type, s.Seed);
c = rand(1, 2);
rng(s);
printf('%d\n', isequal(c, rand(1, 2)));
rng('default');
printf('%.15g\n', rand());
printf('%g %g\n', sumsq([1 2 3]), sumsq([1 2; 3 4])(2));
disp(sumsq([1 2; 3 4], 2)')
printf('%d %d %d\n', size_equal([1 2], [3 4]), size_equal(1, [1 2]), size_equal(ones(2, 3), zeros(2, 3), 1:6));
disp(resize([1 2; 3 4], 3, 3))
disp(resize(magic(4), [2 3]))
C = mat2cell(reshape(1:12, 3, 4), [1 2], [3 1]);
printf('%s ', mat2str(size(C)), mat2str(C{2, 1}), mat2str(C{1, 2}));
printf('\n');
D = mat2cell((1:6)', [2 4]);
printf('%s %s\n', mat2str(D{1}), mat2str(D{2}));
printf('[%s] [%s]\n', cstrcat('ab ', 'cd'), cstrcat());
printf('%d %d %d %d\n', compare_versions('1.6.3', '1.4.0', '>='), compare_versions('2.0', '2.0.0', '=='), ...
       compare_versions('1.10', '1.9', '>'), compare_versions('3.1', '3.2', '<'));
disp(isna([1 NA NaN]))
x = struct('a', {1, 2});
x = subsasgn(x, substruct('()', {2}, '.', 'a'), 9);
printf('%d %d\n', x(1).a, x(2).a);
m = subsasgn(zeros(2), substruct('()', {1, ':'}), [5 6]);
disp(m)
