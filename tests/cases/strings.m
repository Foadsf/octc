% strings.m - string handling
s = 'Hello World';
disp(upper(s))
disp(lower(s))
disp(fliplr(s))
disp(length(s))
printf("[%s]\n", strtrim("   padded   "));
parts = strsplit('a,b,,c', ',');
printf("%d parts\n", numel(parts));
for k = 1:numel(parts)
  printf("<%s>", parts{k});
end
printf("\n");
disp(strjoin({'x', 'y', 'z'}, '-'))
disp(strrep('the cat sat', 'at', 'og'))
disp(regexprep('abc123def', '\d+', '#'))
disp(num2str(pi))
disp(num2str(42))
disp(num2str([1 2 3]))
disp(num2str(-0.5))
disp(mat2str([1 2; 3 4.5]))
disp(int2str(2.7))
x = str2num('[1 2 3]');
disp(sum(x))
disp(str2double('3.25') * 2)
disp(strcmp('abc', 'abc'))
disp(strcmpi('ABC', 'abc'))
disp(strcmp({'a', 'b', 'c'}, 'b'))
idx = strfind('abcabcabc', 'bc')
t = sprintf('%5.2f|%-6s|%03d', 3.14159, 'ab', 7)
u = ["double", ' and ', 'single']
w = ['abc'; 'def']
disp(w(2, :))
n = numel(sprintf('%d,', 1:5))
c = num2str(3.14159, 8)
r = regexp('one two three', '\w+', 'match')
[tok] = regexp('key=value', '(\w+)=(\w+)', 'tokens');
printf("%s -> %s\n", tok{1}{1}, tok{1}{2});
disp(isspace('a b'))
disp(double('AZ'))
disp(char([72 105]))
z = blanks(3);
printf("[%s]\n", z);
disp(any(isletter('123a')))
fprintf('%s\n', 'done');
fprintf('%d-%d\n', [1 2; 3 4]);
fprintf('no newline then ');
fprintf('newline\n');
q = sprintf('%d', [])
v = sprintf('%s=%d;', 'a', 1, 'b', 2)
