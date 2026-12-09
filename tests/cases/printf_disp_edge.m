% printf %s with numeric data, and display of empty values
printf('%s\n', [72 105 33]);
printf('[%s]\n', 'abc', [100 101]);
printf('%d %s\n', 'abc');
printf('<%s>', [72 105 1.5 33]); printf('\n');
printf('%s|', [300 65 66]); printf('\n');
x = sprintf('%s', uint8([111 107]))
disp([]);
disp(zeros(0, 3));
disp('');
disp({});
disp(cell(0, 2));
disp(int8([]));
disp(single(zeros(2, 0)));
disp(true(0, 1));
disp(zeros(0, 3, 2));
disp(1:0);
s = struct([]);
printf('%d %d %d\n', size(s), numel(fieldnames(s)));
t = struct(struct('a', 1));
disp(t.a);
