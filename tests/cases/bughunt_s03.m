1;
% bughunt_s03 - transpose of a string literal (S3)
x = 'ab';
y = x';
printf("%d %d\n", size(y))
disp(y(1))
disp(y(2))
z = 'ab' ';
printf("%d %d\n", size(z))
disp(z(1))
disp(z(2))
