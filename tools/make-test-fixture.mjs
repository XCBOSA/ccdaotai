import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root=path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const output=process.argv[2];
if(!output)throw Error('Pass the fixture destination in an isolated CCD QA worktree');
const files={'project.json':fs.readFileSync(path.join(root,'project.json')).toString('base64')};
function add(dir) {
    for(const e of fs.readdirSync(path.join(root,dir),{withFileTypes:true})) {
        const name=dir+'/'+e.name;
        if(e.isDirectory())add(name);
        else if(e.isFile() && !e.name.startsWith('.'))
            files[name]=fs.readFileSync(path.join(root,name)).toString('base64');
    }
}
add('Contents');
fs.writeFileSync(output,JSON.stringify(files));
