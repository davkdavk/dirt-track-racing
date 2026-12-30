#!/usr/bin/env python3
"""The Xbox 360 version's shaders as text for OpenGL 3.3: what is pushed there is an array of vec4 here."""
import os, re, sys
print('// Made by make_shaders.py')
for path in sys.argv[1:]:
    text = open(path, encoding='utf-8').read()
    push = re.search(r'layout\(push_constant\) uniform \w+ \{(.*?)\} push;\n', text, re.S)
    if push:
        at, body = 0, text[:push.start()] + text[push.end():]
        for kind, name, count in re.findall(r'(mat4|vec4) (\w+)(?:\[(\d+)\])?;', push[1]):
            if kind == 'mat4':
                body = body.replace('push.' + name + '[', 'push_' + name + '[').replace('push.' + name, 'mat4(' + ', '.join('push[%d]' % (at + i) for i in range(4)) + ')')
                body = re.sub(r'push_%s\[(\d)\]' % name, lambda m, at=at: 'push[%d]' % (at + int(m[1])), body)
                at += 4
            elif count:
                body = re.sub(r'push\.%s\[(\d+)\]' % name, lambda m, at=at: 'push[%d]' % (at + int(m[1])), body)
                at += int(count)
            else:
                body = re.sub(r'push\.%s\b' % name, 'push[%d]' % at, body)
                at += 1
        text = body.replace('#version 450\n', '#version 450\nuniform vec4 push[%d];\n' % at)
    text = text.replace('#version 450', '#version 330 core')
    text = re.sub(r'layout\(set = 0, binding = \d\) ', '', text)
    vertex = path.endswith('.vert')
    # Places between the two shaders go by name here.
    text = re.sub(r'layout\(location = \d\) (?=%s )' % ('out' if vertex else 'in'), '', text)
    assert 'push.' not in text, path
    print('static const char* const %s = R"(%s)";' % (os.path.basename(path).replace('.', '_'), text))
