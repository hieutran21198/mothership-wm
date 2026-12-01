# Home điều phối nhiệm vụ và hoàn thiện theme Mothership WM

Khi quay về Home, người dùng cần biết Node nào đang làm gì, việc nào đang chờ mình, kết quả nào đủ bằng chứng để dùng tiếp. Mỗi Node là nơi thực hiện nhiệm vụ. Agent Home giúp giao việc, giải thích tình hình và hỗ trợ đánh giá. Mục tiêu của đợt rà soát là tìm trở ngại quan sát được, rồi mới chọn tính năng để giải quyết chúng.

Đây là bản đề xuất ngày 01/12/2026. Phạm vi người dùng đã chọn bao gồm toàn bộ theme và các luồng chức năng. Win+Tab và tìm cửa sổ đã có. Người dùng đã chốt flow và yêu cầu triển khai.

**Comms để chat và giao việc. Map diễn tả công việc.** Bạn nói với Home trong Comms. Trên Map, bạn thấy mục tiêu, tàu nào nhận việc, khi nào Docs chuyển bản nháp cho Ops và điều gì đang chờ mình. Chọn tàu để đọc phần việc hoặc mở đúng bản kết quả. Bản thử đặt câu trả lời và lời xác nhận của bạn trong Comms. [Thử một mục tiêu với hai Node](concept.html)

**Cách nghiệm thu đi theo mục tiêu.** Người dùng có thể chỉ rõ việc nào tự hoàn thành khi giao đủ đầu ra và việc nào chờ mình duyệt. Khi lời giao bỏ trống lựa chọn, agent Home chọn theo mục tiêu và giao cho Node. Home hiển thị cách kết thúc đã chọn để người dùng có thể điều chỉnh. Yêu cầu cấp quyền trong lúc chạy vẫn đi theo từng thao tác.

**Home được tự giao thêm việc trong phạm vi mục tiêu.** Khi một Node báo kết quả hoặc phát hiện vấn đề, agent Home có thể giao một Node sửa và một Node kiểm lại, kể cả khi hai lượt này phát sinh sau lần giao đầu tiên. Home trình đầu ra cuối theo cách nghiệm thu của mục tiêu gốc. Các lượt trung gian vẫn xem được trên Home.

**Map mở theo mục tiêu.** Khi quay về Home, người dùng thấy mục tiêu đang ở bước nào và có cần mình quyết định hay chưa. Từ mục tiêu đó, họ chọn tàu để xem phần việc của từng Node. Ví dụ, với mục tiêu soạn thông báo cập nhật app, Docs đã giao bản nháp và Ops đang kiểm ngày phát hành. [Thử mở Docs hoặc Ops trên Map](concept.html#handoff)

**Home dừng khi hết hướng kiểm tra mới.** Nếu còn nguồn chưa xem hoặc phép kiểm khác có thể giải quyết đúng trở ngại trong phạm vi mục tiêu, Home tự giao bước đó. Khi đã hết hướng, Home ngừng giao thêm, giữ kết quả hiện có và hỏi đúng dữ kiện còn thiếu. Người dùng thấy mỗi Node đã thử gì và thu được gì. Số vòng đã chạy là thông tin lịch sử.

[Thử bản mô phỏng](concept.html) · [Xem lượt bàn giao từ Docs sang Ops trong bản thử](evidence/comms-map-handoff.webp) · [Xem audit theme và bằng chứng](theme.md)

## Khi bốn Node cùng đợi một người

![Home thực tế khi có bốn Node chờ duyệt](evidence/home-atlas.webp)

Mình dùng bàn phím trong một phiên Wayland con để mở Comms, giao việc cho Docs, vào Detail và bấm duyệt yêu cầu lưu tệp mô phỏng. Journal ghi nhận đúng lần chạy, sau đó Docs trả kết quả. Ở phiên Classic độc lập, bấm từ chối đóng đúng yêu cầu và Detail chuyển sang Cancelled. Cả hai luồng đều đã có trong sản phẩm. [Detail Atlas](evidence/detail-atlas.webp) · [Detail Classic](evidence/detail-classic.webp)

Tiếp đó, mình tạo Design từ Comms và giao bốn nhiệm vụ riêng cho Docs, Ops, Research và Design. Journal ghi bốn yêu cầu chờ duyệt. Cả bốn tàu có dấu chú ý. Danh sách **Delegated** hiện Design, Research và Ops. Docs đến trước và phải tìm lại trên bản đồ hoặc trong lịch sử chat. Trên khung 900 × 650, bốn tàu vẫn hiện, nhưng chỉ còn ít chỗ để đọc lịch sử. [Ảnh compact ở 150%](evidence/compact-atlas.webp) · [Mã dựng danh sách](../../../apps/panel/coordinator_preview_native.go#L615)

| Việc người dùng muốn làm | Hiện trạng và hệ quả |
| --- | --- |
| Biết ngay việc nào cần quyết định | Danh sách gần đây dừng ở ba Node. Backend hỗ trợ bốn ship chạy đồng thời. Một thông báo đã đọc cũng có thể thuộc một việc đang chờ. Số chưa đọc không trả lời được còn bao nhiêu quyết định mở. [Giới hạn thực thi](../../../services/desktopd/internal/app/coordinator_provider_effects.go#L330) |
| Xem sản phẩm trước khi nghiệm thu | Sau lần bấm cho phép lưu, Docs trả về một đoạn văn có tên tệp. Detail ở phiên thử có **Inspect session** và **Enter Node**. Trong mã, khi các assignment của mục tiêu qua chat trả kết quả, mục tiêu có thể tự chuyển sang Completed. Người dùng thiếu chỗ ghi “tôi đã xem và chấp nhận bản này”. [Ảnh sau khi trả kết quả](evidence/result-atlas.webp) · [Quy tắc trạng thái](../../../services/desktopd/internal/app/coordinator_preview.go#L234) |
| Trả lại cho đúng Node để sửa | Ô gửi hướng dẫn trong Node xuất hiện khi assignment đang Working. Backend của provider thật nhận steer khi lần chạy đã dừng hoặc trả kết quả. Cần đối chiếu hai điều kiện để có đường sửa dùng được. Phát hiện này đến từ mã. [Panel](../../../apps/panel/coordinator_preview_native.go#L447) · [desktopd](../../../services/desktopd/internal/app/coordinator_providers.go#L250) |
| Hỏi agent “cái gì đang kẹt?” | Home agent có công cụ xem danh sách ship và giao việc. Công cụ liệt kê chủ yếu trả khả năng nhận việc. Agent chưa có truy vấn chuyên đọc các yêu cầu chờ, kết quả và lịch sử theo lần chạy. Chat có thể có một phần thông tin từ các lượt trước. [Công cụ Home](../../../services/desktopd/internal/app/coordinator_provider_effects.go#L249) |
| Dùng một Node mới để thực hiện việc thật | Node vừa tạo có mặt trên bản đồ. Với provider thật, cần gắn thư mục làm việc qua cấu hình lúc khởi động. Trường hợp này dễ tạo kỳ vọng sai nếu chỉ nhìn vào việc tàu đã xuất hiện. [Thiết lập Node](../../../services/desktopd/README.md#home-chat) |
| Trả lời câu hỏi mở của agent | Agent ngoài qua MCP có đường hỏi và nhận câu trả lời. Ở adapter Codex do Home quản lý, nhánh requestUserInput hiện trả tập trả lời rỗng. Cần kiểm tra từng provider khi thiết kế việc “chờ thông tin”. [Adapter Codex](../../../services/desktopd/internal/agentprovider/codex/requests.go#L45) |

## Một vòng công việc đề xuất

1. Trong **Comms**, bạn nhắn “Soạn thông báo cập nhật app. Cho mình xem bản cuối trước khi gửi.”
2. Trên **Map**, mục tiêu xuất hiện. Tàu Docs nhận việc. Khi Docs giao bản nháp, Map thể hiện lượt bàn giao sang Ops và ghi rõ Ops đang kiểm ngày phát hành.
3. Nếu cả bản nháp lẫn lịch phát hành đều thiếu ngày, **Map** giữ dấu chờ trên mục tiêu. **Comms** hỏi “App sẽ phát hành ngày nào?”. Bạn trả lời một lần. Docs sửa và Ops kiểm lại trong cùng mục tiêu.
4. **Map** hiện bản đã kiểm và trạng thái chờ duyệt. Trong bản thử, bạn đọc bản đó trên Map rồi chấp thuận hoặc gửi góp ý ở **Comms**. Nếu mục tiêu cho phép tự hoàn thành, Map chuyển sang hoàn thành ngay khi đủ đầu ra.

| Bước | Việc người dùng hoặc agent làm | Cách biết thiết kế đạt |
| --- | --- | --- |
| Giao việc | Trong Comms, Home ghi mục tiêu, đầu ra mong đợi và cách nghiệm thu đã chọn. Đề xuất hiển thị Node phụ trách, tiêu chí hoàn thành và workspace khi giao. | Người dùng biết việc chạy ở đâu, cần nhận lại gì và liệu Home có giữ kết quả chờ mình duyệt. |
| Quan sát | Trên Map, mở mục tiêu để thấy các Node tham gia. Khi có bàn giao, thể hiện đường đi, Node nhận và việc tiếp theo. Chọn tàu để xem kết quả rồi trở về mục tiêu. | Với một mục tiêu có hai Node, biết ai đang phụ trách bước hiện tại. Khi có bốn yêu cầu chờ duyệt, tìm được cả bốn, kể cả yêu cầu cũ nhất. |
| Cấp quyền hoặc giải đáp | Map đánh dấu Node hoặc mục tiêu đang chờ. Từ đó mở đúng yêu cầu. Comms hiển thị hành động, đối tượng và hệ quả của đồng ý hoặc từ chối. Với câu hỏi thiếu thông tin, cho trả lời bằng văn bản nếu provider hỗ trợ. | Quyết định áp dụng đúng request đang sống và đúng lần chạy. Nhấn lặp, request bị rút hoặc một phiên khác đã xử lý đều có kết quả rõ. |
| Đánh giá kết quả | Từ mục tiêu hoặc tàu trên Map, mở sản phẩm, tiêu chí, phần đã kiểm tra và phần còn thiếu. Dùng link tệp trong workspace, trích đoạn tài liệu, diff hoặc ảnh theo loại việc. Agent có thể chỉ ra chỗ thiếu và dẫn về bằng chứng. | Người dùng mở đúng phiên bản, thấy điều gì do Node báo và điều gì đã có bằng chứng. Khi tệp thiếu hoặc không còn mở được, Home giữ dấu vết. |
| Kết thúc theo mục tiêu | Với mục tiêu tự hoàn thành, Home ghi nhận khi Node giao đủ đầu ra. Với mục tiêu cần người duyệt, Home giữ kết quả ở hàng chờ để người dùng chấp nhận hoặc trả sửa. | Cùng một Node nhận hai mục tiêu có thể cho ra hai trạng thái khác nhau. Quyết định cho phép ghi tệp chỉ khép yêu cầu cấp quyền. |
| Quay lại sau gián đoạn | Khi Home mở lại, phục hồi việc đang chờ, kết quả đã về và lượt chạy có kết cục chưa biết. Agent tóm tắt từ cùng dữ liệu mà người dùng có thể mở kiểm tra. | Khởi động lại khi vừa cho phép nhưng chưa có kết quả không chạy lại thao tác. Người dùng chọn tiếp tục sau khi xem trạng thái. |

### Khi một Node báo kết quả

Ví dụ, người dùng giao mục tiêu “chuẩn bị hướng dẫn rollback để tôi duyệt”. Ops đọc bản đầu và báo thiếu bước xác minh sau khi khôi phục. Home tự giao Docs bổ sung bước đó, rồi chuyển bản sửa cho Ops kiểm lại. Khi đạt tiêu chí, Home trình đúng bản Ops vừa kiểm để người dùng nghiệm thu. Thực hiện rollback trên hệ thống thật nằm ngoài mục tiêu soạn tài liệu.

| Sự kiện | Phản ứng đề xuất |
| --- | --- |
| Docs báo tiến độ | Cập nhật trạng thái hiển thị của Docs. Dòng tiến độ có thể đến nhiều lần trong cùng lượt làm việc. |
| Ops phát hiện bản 1 thiếu bước xác minh | Gắn nhận xét vào bản 1 và giao Docs sửa trong cùng mục tiêu. |
| Docs nộp bản 2 | Giao Ops kiểm lại bản 2. Nếu sự kiện nộp bản được phát lại sau khi nối lại kết nối, mỗi phiên bản chỉ sinh một lượt kiểm tương ứng. |
| Node xin quyền cho một thao tác | Hiện đúng hành động và đối tượng trong hàng chờ. Node tiếp tục theo câu trả lời cho đúng yêu cầu đó. |
| Ops chưa tìm thấy người phụ trách rollback | Nếu mới xem bản hướng dẫn, Home có thể giao Ops đối chiếu lịch trực. Đổi Node để đọc lại cùng tài liệu với cùng cách kiểm tra sẽ lặp lại việc đã làm. |
| Cả tài liệu và lịch trực đều thiếu thông tin | Home chuyển mục tiêu sang chờ thông tin. Hiện “Docs đã kiểm tra bản hướng dẫn và Ops đã kiểm tra lịch trực. Cả hai đều thiếu tên người phụ trách” rồi hỏi “Ai phụ trách rollback cho bản phát hành này?”. Với câu trả lời mới, tiếp tục đúng mục tiêu và kiểm lại phần đó. |
| Đầu ra cuối đã đủ | Áp dụng cách nghiệm thu đã ghi khi giao. Nếu cần người duyệt, đưa đúng phiên bản sản phẩm về Home. |

Hiện desktopd đã ghi sự kiện trước khi gọi provider. Kết quả có thể đánh thức một lượt Home để tổng hợp, nhưng lượt đó chưa được giao việc tiếp. Muốn dùng sự kiện của Ops để giao một lượt sửa ở Docs cần mở rộng hợp đồng này. Đề xuất ghi quan hệ giữa sự kiện nguồn và lượt giao mới để xử lý lại một sự kiện không tạo thêm một việc trùng. [Phạm vi của lượt Home](../../architecture/README.md#home-comms) · [Xử lý kết quả từ Node](../../../services/desktopd/internal/app/coordinator_provider_effects.go#L168)

**Nơi giữ dữ liệu.** desktopd đã có journal, attempt, request và luồng sự kiện. Đề xuất ghi cách nghiệm thu khi tạo mục tiêu, giữ lựa chọn đó qua retry và khởi động lại, rồi gắn quyết định của người duyệt với phiên bản kết quả. Panel và agent Home cùng đọc trạng thái này. Với dữ liệu cũ, Home chỉ hiển thị thông tin thực sự đã ghi nhận. [Kiến trúc Home Comms](../../architecture/README.md#home-comms)

Với provider hiện tại, mỗi lần giao cho một Node tạo một objective riêng, còn retry giữ mã objective và tăng số lần thực hiện. Đề xuất nối từng việc phát sinh với mục tiêu ban đầu, sự kiện đã tạo ra nó và phiên bản đầu ra. Giới hạn ba lần thực hiện mỗi việc và bốn lượt giao mỗi lượt Home chưa giới hạn tổng số vòng qua nhiều việc khác nhau. Đề xuất phát hiện vòng lặp ở cấp mục tiêu để người dùng biết đã thử gì và còn vướng ở đâu. [Giao việc cho Node](../../../services/desktopd/internal/app/coordinator_provider_effects.go#L317) · [Giới hạn retry](../../../services/desktopd/internal/app/coordinator_providers.go#L250)

**Cách thể hiện trên Map.** Hai bên dùng cùng mục tiêu và cùng sự kiện. Khi Docs giao bản nháp cho Ops, Map thể hiện một lượt bàn giao giữa hai tàu và giữ chữ “Ops đang kiểm” sau khi hiệu ứng kết thúc. Khi tắt chuyển động, thông tin đó hiện ngay. Khi bốn Node cùng chờ, cả bốn vẫn có thể chọn trên Map. Comms giữ cuộc trò chuyện khi người dùng xem từng tàu. Bản thử mở yêu cầu từ Map sang Comms để trả lời hoặc duyệt. Các thao tác đã có ở Detail của tàu vẫn theo hợp đồng Center Map. [Hợp đồng Home Comms và Map](../../software-knowledges/system/center-map-ui.md#hud-language) · [Thử hai kịch bản](concept.html)

## Những ý tưởng đáng thử tiếp

| Pain point | Ý tưởng | Khi nào đáng đầu tư |
| --- | --- | --- |
| Mất dấu sau khi rời Home | Agent tóm tắt “từ lần cuối bạn xem” với liên kết đến từng thay đổi. Hiển thị lý do việc này cần chú ý. | Khi danh sách quyết định đã có dữ liệu và có thể so bản tóm tắt với cùng một mốc journal. |
| Người dùng phải tự chuyển kết quả giữa hai Node | Gắn sản phẩm của Research làm đầu vào cho Docs. Home cho thấy bản nào đã được dùng, việc nào có thể chạy song song và việc nào đang chờ. | Khi hai nhiệm vụ thực sự phụ thuộc cùng một sản phẩm. Bắt đầu bằng bàn giao một tệp trước khi thiết kế sơ đồ phụ thuộc tổng quát. |
| Agent báo “xong” nhưng chưa đủ cơ sở | Cho một Node khác phản biện kết quả theo tiêu chí đã giao. Hiển thị bằng chứng và điểm bất đồng cho người ra quyết định. | Khi người dùng cần đánh giá độc lập. Cân nhắc chi phí thêm một lượt agent và độ trễ. |
| Khó chọn Node để giao | Cho từng Node hiện mục đích, workspace, trạng thái sẵn sàng. Agent đề xuất Node phù hợp và giải thích ngắn. | Thử đầu tiên với một Node đã cấu hình và một Node mới chưa có thư mục. Việc tạo worktree tự động là một ý tưởng riêng. |
| Quá nhiều thông báo ít giá trị | Gộp thay đổi tiến độ theo nhiệm vụ. Báo ngay khi người dùng có một quyết định mới, rút thông báo khi yêu cầu hết hiệu lực, vẫn giữ lịch sử. | Khi có nhiều Node hoạt động. Kiểm tra trạng thái đang chờ độc lập với đã đọc/chưa đọc. |
| Muốn đánh giá tốc độ và chất lượng cả đội | Hiện thời gian chờ quyết định, số vòng trả sửa, đầu ra đã được chấp nhận. Mission Log đang ghi thời gian ở Node, nên phải lấy các số liệu công việc từ journal nhiệm vụ. | Khi trạng thái và mốc thời gian có nghĩa ổn định. Tránh dùng thời gian ở một Node để kết luận agent làm việc hiệu quả. |

Một tham chiếu là GitHub Agents. Từ danh sách phiên, người dùng theo dõi tiến độ rồi mở sản phẩm cụ thể để review và yêu cầu sửa. Với Mothership, điểm có thể học là liên kết giữa lần chạy và đầu ra. Một bản thiết kế, bản tóm tắt hay tài liệu từ Node cũng cần liên kết tương tự. [GitHub Agent management](https://docs.github.com/en/copilot/concepts/agent-capabilities/choosing-and-delegating-agent-work/agent-management)

## Thứ tự đề xuất

1. **Hiện đủ mọi việc đang chờ và xác minh các sửa đổi theme.** Thử giao trong Comms rồi mở từng tàu theo mục tiêu trên Map. Dùng kịch bản bốn Node để kiểm cả yêu cầu đến trước. Xác minh rằng người dùng nhìn ra lượt bàn giao và bước đang chạy kể cả khi tắt chuyển động. Dùng ảnh Comms đã kiểm lại và các phép thử menu GTK, nút nhóm cửa sổ đã đạt làm mốc hồi quy. Ưu tiên những trạng thái còn thiếu trong ma trận theme. [Trạng thái kiểm tra theme](theme.md)
2. **Khép vòng từ kết quả đến quyết định.** Thử hai mục tiêu trên cùng Node, một mục tiêu tự hoàn thành khi giao đủ đầu ra và một mục tiêu chờ người duyệt. Thử cả một vòng trả sửa, tệp thiếu, quyết định hết hiệu lực, khởi động lại và kết quả từ phiên bản cũ.
3. **Cho Home quan sát và tự điều phối các Node.** Thử trọn vòng Docs soạn, Ops phát hiện lỗi, Docs sửa và Ops kiểm lại. Thử một lần khi còn lịch trực để kiểm và một lần khi hai nguồn đã cạn. Lần đầu Home tự tiếp tục. Lần sau Home hỏi đúng thông tin còn thiếu. Đóng rồi mở Home và phát lại sự kiện để xác minh không giao trùng hay hỏi lại câu đã trả lời.
4. **Mở rộng theo nhu cầu phát hiện.** Thử cấu hình workspace từ Node Detail, bàn giao giữa Node hoặc phản biện độc lập theo một tình huống thực tế. Tiến hành phần theme còn lại theo ma trận bề mặt, input và chuyển động trong audit. [Ma trận và cách nghiệm thu](theme.md#ma-trận-kiểm-tra-tiếp)

## Bằng chứng của vòng lập kế hoạch

- Mã được đọc tại commit `68a0ad6`. Hai phiên dùng candidate có sẵn `build-xhGI0a43`, bản Atlas và Classic trong checkout, profile và socket tách riêng. Candidate được tạo trước commit và chưa đối chiếu byte-for-byte với HEAD. Cả hai phiên đã thoát. Khi chuẩn bị bản kế hoạch cho duyệt, đã kiểm tra riêng đầu Comms Atlas trên candidate mới `build-PANT6Drm` và chạy lại bốn task theme/WM trên checkout.
- Các phím, click, UI GTK, WM, desktopd, journal và ảnh là thật trong phiên lồng. Provider và thao tác lưu tệp là mô phỏng xác định. Ở vòng lập kế hoạch, các nhận xét về adapter thật đến từ mã. Hiệu năng GPU/TTY, việc nhận sự kiện từ provider thật và thao tác vật lý vẫn cần kiểm chứng.
- Preview HTML là bản thử của kế hoạch. Ảnh phiên con cung cấp khung Atlas và hình tàu. Trong chế độ mô phỏng, trạng thái, lựa chọn tàu, bàn giao và kết quả trên Map thay đổi theo cùng sự kiện với Comms. Có thể thử cấp quyền, mở bản đã kiểm, trả sửa và nghiệm thu. Đã thử giao việc, xem tàu bằng bàn phím, giữ câu trả lời đang soạn khi mở chi tiết, trả sửa, nghiệm thu theo hai cách và tắt chuyển động trên khung hẹp. Các phép thử này chạy trên bản HTML.

## Trạng thái kế hoạch

Người dùng đã chốt kế hoạch ngày 01/12/2026. Comms là nơi chat và giao việc. Map diễn tả mục tiêu, bàn giao và kết quả. Hợp đồng triển khai nằm trong [luồng Home Comms](../../software-knowledges/flows/work-with-agents.md#home-comms).

## Kiểm chứng phần triển khai

Trong phiên Atlas riêng, người kiểm thử gõ mục tiêu soạn thông báo trong Comms. Docs giao bản nháp cho Ops. Khi cả bản nháp và lịch phát hành đều thiếu ngày, Home hỏi trong Comms. Trả lời “friday” đã kích hoạt vòng sửa và kiểm lại. Chọn **Request changes**, nhập góp ý rồi chọn **Accept this version** chỉ khép mục tiêu sau khi Ops trả bản đã sửa. Trên Classic, bốn Node có thể chờ cùng lúc, kể cả trên khung 900 × 650 ở scale 150%. [Ảnh bàn giao](evidence/goal-classic-handoff.webp) · [Bốn yêu cầu cùng chờ](evidence/goal-classic-four-requests.webp)

Bài thử liên tiến trình dùng desktopd, Unix socket và adapter Codex thật với app-server cục bộ có kịch bản. Docs ghi `release.md`. Ops tính SHA-256 độc lập và trả `verification.txt`. Sau góp ý về rollback, cả hai Node làm thêm một lượt. Lệnh duyệt bản 17 bị từ chối vì đã có bản 35. Duyệt bản 35 thành công, journal ghi Completed ở sự kiện 37. Các số này thuộc riêng lần thử đó. Khi mở lại profile trong phiên Atlas, Detail đọc được toàn bộ tệp của bản hiện tại. Chọn lần giao trước cho thấy cảnh báo tệp đã thay đổi và giữ đúng trích đoạn cũ. [Tệp đã kiểm](evidence/goal-atlas-returned-file.webp) · [Mở phiên bản cũ](evidence/goal-atlas-older-result.webp)

Bộ kiểm thử cũng bao phủ khởi động lại, trả lời khi Home đang bận, hai mục tiêu cạnh tranh, nhiều trang kết quả, tệp thay đổi hoặc đã mất, và chặn việc dùng kết quả cũ để nghiệm thu sau một yêu cầu sửa. Phạm vi kiểm chứng sử dụng provider cục bộ có kịch bản và phiên Wayland lồng. Chất lượng phán đoán của mô hình trên tài khoản thật và chuyển động trên GPU/TTY vật lý cần nghiệm thu riêng.

Bản build để thử là `bin/candidates/build-4zYgya23`. Bản này đã qua `mothership:candidate`, `mothership:smoke-native` và `mothership:smoke-agent`. Ảnh Atlas sau đây chụp từ chính candidate khi Docs giao bản nháp và Ops bắt đầu kiểm. [Comms và Map trong phiên Atlas](evidence/goal-atlas-handoff.webp)
